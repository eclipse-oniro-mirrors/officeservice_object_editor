/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026-2026. All rights reserved.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include <gtest/gtest.h>
#include <gmock/gmock.h>
#include <atomic>
#include <map>
#include <mutex>
#include <thread>
#include "ability_handler.h"
#include "hilog_object_editor.h"
#include "ipc_skeleton.h"
#include "native_object_editor_types.h"
#include "stub.h"
#define private public
#include "object_editor_extension.h"
#undef private

using namespace testing;
using namespace testing::ext;

namespace OHOS {
namespace AbilityRuntime {
using namespace OHOS::AppExecFwk;

class ObjectEditorExtensionTest : public testing::Test {
public:
    static void SetUpTestCase();
    static void TearDownTestCase();
    void SetUp();
    void TearDown();
    std::shared_ptr<ObjectEditorExtension> extension_;
};

void ObjectEditorExtensionTest::SetUpTestCase()
{
}

void ObjectEditorExtensionTest::TearDownTestCase()
{
}

void ObjectEditorExtensionTest::SetUp()
{
    extension_ = std::make_shared<ObjectEditorExtension>();
}

void ObjectEditorExtensionTest::TearDown()
{
    extension_ = nullptr;
}

namespace {
// Test constants for bug10 (CONC-20261008) regression tests: CreateObject's
// map check + insert must be one critical section so a concurrent Close on
// the same documentId can never interleave between them.
// Must match the file-local OESA_UID in object_editor_extension.cpp.
constexpr int32_t TEST_OESA_UID = 7061;
constexpr uint32_t TEST_CALLER_TOKEN_ID = 4321;
constexpr int32_t CREATE_CLOSE_STRESS_ROUNDS = 200;

std::mutex g_eventMutex;
int32_t g_attachCount = 0;
int32_t g_detachCount = 0;
std::map<ContentEmbed_Object *, int32_t> g_attachPerObject;
std::map<ContentEmbed_Object *, int32_t> g_detachPerObject;

void RecordOnAttach(ContentEmbed_ExtensionInstanceHandle instance, ContentEmbed_ObjectHandle object)
{
    (void)instance;
    std::lock_guard<std::mutex> lock(g_eventMutex);
    ++g_attachCount;
    ++g_attachPerObject[object];
}

void RecordOnDetach(ContentEmbed_ExtensionInstanceHandle instance, ContentEmbed_ObjectHandle object)
{
    (void)instance;
    std::lock_guard<std::mutex> lock(g_eventMutex);
    ++g_detachCount;
    ++g_detachPerObject[object];
}

void ResetEvents()
{
    std::lock_guard<std::mutex> lock(g_eventMutex);
    g_attachCount = 0;
    g_detachCount = 0;
    g_attachPerObject.clear();
    g_detachPerObject.clear();
}

pid_t MockGetCallingUid()
{
    return TEST_OESA_UID;
}

void SetupInstance(ObjectEditorExtensionTest &test)
{
    test.extension_->ceInstance_ = std::make_shared<ContentEmbed_ExtensionInstance>();
    test.extension_->ceInstance_->onObjectAttachFunc = RecordOnAttach;
    test.extension_->ceInstance_->onObjectDetachFunc = RecordOnDetach;
}

std::unique_ptr<ObjectEditor::ObjectEditorDocument> MakeDocument(const std::string &documentId,
    ObjectEditor::OperateType operateType = ObjectEditor::OperateType::UNKNOWN)
{
    auto document = std::make_unique<ObjectEditor::ObjectEditorDocument>();
    document->SetDocumentId(documentId);
    document->SetOperateType(operateType);
    return document;
}

/**
 * @tc.name Create_002
 * @tc.desc Test Create method with null runtime
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, Create_002, TestSize.Level1)
{
    std::unique_ptr<Runtime> runtime = nullptr;
    ObjectEditorExtension* extension = ObjectEditorExtension::Create(runtime);
    EXPECT_NE(extension, nullptr);
    delete extension;
}

/**
 * @tc.name CallbackEnter_001
 * @tc.desc Test CallbackEnter method with valid code
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, CallbackEnter_001, TestSize.Level1)
{
    uint32_t code = 1;
    int32_t ret = extension_->CallbackEnter(code);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_OK);
}

/**
 * @tc.name CallbackEnter_002
 * @tc.desc Test CallbackEnter method with zero code
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, CallbackEnter_002, TestSize.Level1)
{
    uint32_t code = 0;
    int32_t ret = extension_->CallbackEnter(code);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_OK);
}

/**
 * @tc.name CallbackExit_001
 * @tc.desc Test CallbackExit method with valid parameters
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, CallbackExit_001, TestSize.Level1)
{
    uint32_t code = 1;
    int32_t result = ObjectorEditorExtensionErrCode::EXTENSION_OK;
    int32_t ret = extension_->CallbackExit(code, result);
    EXPECT_EQ(ret, result);
}

/**
 * @tc.name CallbackExit_002
 * @tc.desc Test CallbackExit method with error result
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, CallbackExit_002, TestSize.Level1)
{
    uint32_t code = 1;
    int32_t result = ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER;
    int32_t ret = extension_->CallbackExit(code, result);
    EXPECT_EQ(ret, result);
}

/**
 * @tc.name GetCEContext_001
 * @tc.desc Test GetCEContext method before Init
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, GetCEContext_001, TestSize.Level1)
{
    auto context = extension_->GetCEContext();
    EXPECT_EQ(context, nullptr);
}

/**
 * @tc.name GetSnapshot_001
 * @tc.desc Test GetSnapshot method with null ceInstance
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, GetSnapshot_001, TestSize.Level1)
{
    std::string documentId = "test_document_id";
    ErrCode ret = extension_->GetSnapshot(documentId);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER);
}

/**
 * @tc.name GetSnapshot_002
 * @tc.desc Test GetSnapshot method with empty documentId
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, GetSnapshot_002, TestSize.Level1)
{
    std::string documentId = "";
    ErrCode ret = extension_->GetSnapshot(documentId);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER);
}

/**
 * @tc.name DoEdit_001
 * @tc.desc Test DoEdit method with null ceInstance
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, DoEdit_001, TestSize.Level1)
{
    std::string documentId = "test_document_id";
    ErrCode ret = extension_->DoEdit(documentId);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER);
}

/**
 * @tc.name DoEdit_002
 * @tc.desc Test DoEdit method with empty documentId
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, DoEdit_002, TestSize.Level1)
{
    std::string documentId = "";
    ErrCode ret = extension_->DoEdit(documentId);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER);
}

/**
 * @tc.name GetEditStatus_001
 * @tc.desc Test GetEditStatus method with null ceInstance
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, GetEditStatus_001, TestSize.Level1)
{
    std::string documentId = "test_document_id";
    bool isEditing = false;
    bool isModified = false;
    ErrCode ret = extension_->GetEditStatus(documentId, &isEditing, &isModified);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER);
}

/**
 * @tc.name GetEditStatus_002
 * @tc.desc Test GetEditStatus method with null pointers
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, GetEditStatus_002, TestSize.Level1)
{
    std::string documentId = "test_document_id";
    ErrCode ret = extension_->GetEditStatus(documentId, nullptr, nullptr);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER);
}

/**
 * @tc.name GetEditStatus_003
 * @tc.desc Test GetEditStatus method with one null pointer
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, GetEditStatus_003, TestSize.Level1)
{
    std::string documentId = "test_document_id";
    bool isEditing = false;
    ErrCode ret = extension_->GetEditStatus(documentId, &isEditing, nullptr);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER);
}

/**
 * @tc.name GetEditStatus_004
 * @tc.desc Test GetEditStatus method with other null pointer
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, GetEditStatus_004, TestSize.Level1)
{
    std::string documentId = "test_document_id";
    bool isModified = false;
    ErrCode ret = extension_->GetEditStatus(documentId, nullptr, &isModified);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER);
}

/**
 * @tc.name GetExtensionEditStatus_001
 * @tc.desc Test GetExtensionEditStatus method with null ceInstance
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, GetExtensionEditStatus_001, TestSize.Level1)
{
    bool isEditing = false;
    ErrCode ret = extension_->GetExtensionEditStatus(isEditing);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_ERR_INVALID_UID);
    EXPECT_EQ(isEditing, false);
}

/**
 * @tc.name GetCapability_001
 * @tc.desc Test GetCapability method with null ceInstance
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, GetCapability_001, TestSize.Level1)
{
    std::string documentId = "test_document_id";
    uint32_t bitmask = 0;
    ErrCode ret = extension_->GetCapability(documentId, &bitmask);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER);
}

/**
 * @tc.name GetCapability_002
 * @tc.desc Test GetCapability method with null bitmask
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, GetCapability_002, TestSize.Level1)
{
    std::string documentId = "test_document_id";
    ErrCode ret = extension_->GetCapability(documentId, nullptr);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER);
}

/**
 * @tc.name Close_001
 * @tc.desc Test Close method with null ceInstance
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, Close_001, TestSize.Level1)
{
    std::string documentId = "test_document_id";
    bool isAllObjectsRemoved = false;
    ErrCode ret = extension_->Close(documentId, isAllObjectsRemoved, 0);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_ERR_INVALID_UID);
}

/**
 * @tc.name Close_002
 * @tc.desc Test Close method with empty documentId
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, Close_002, TestSize.Level1)
{
    std::string documentId = "";
    bool isAllObjectsRemoved = false;
    ErrCode ret = extension_->Close(documentId, isAllObjectsRemoved, 0);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_ERR_INVALID_UID);
}

/**
 * @tc.name Initial_001
 * @tc.desc Test Initial method with null document
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, Initial_001, TestSize.Level1)
{
    std::unique_ptr<ObjectEditor::ObjectEditorDocument> document = nullptr;
    sptr<IObjectEditorClientCallback> clientCb = nullptr;
    extension_->moduleLoaded_ = true;
    ErrCode ret = extension_->Initial(std::move(document), clientCb, 0);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_PARAM_INVALID);
}

/**
 * @tc.name Initial_002
 * @tc.desc Test Initial method with null client callback
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, Initial_002, TestSize.Level1)
{
    std::unique_ptr<ObjectEditor::ObjectEditorDocument> document =
        std::make_unique<ObjectEditor::ObjectEditorDocument>();
    sptr<IObjectEditorClientCallback> clientCb = nullptr;
    extension_->moduleLoaded_ = true;
    ErrCode ret = extension_->Initial(std::move(document), clientCb, 0);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_PARAM_INVALID);
}

/**
 * @tc.name CreateObject_001
 * @tc.desc Test CreateObject with null document
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, CreateObject_001, TestSize.Level1)
{
    std::unique_ptr<ObjectEditor::ObjectEditorDocument> document = nullptr;
    sptr<IObjectEditorClientCallback> clientCb = nullptr;
    ErrCode ret = extension_->CreateObject(std::move(document), clientCb, 0);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER);
}

/**
 * @tc.name CreateObject_002
 * @tc.desc Test CreateObject inserts atomically and rejects a duplicate documentId
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, CreateObject_002, TestSize.Level1)
{
    ResetEvents();
    SetupInstance(*this);
    const std::string documentId = "create_object_atomic_doc";
    sptr<IObjectEditorClientCallback> clientCb = nullptr;
    ErrCode ret = extension_->CreateObject(MakeDocument(documentId), clientCb, TEST_CALLER_TOKEN_ID);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_OK);
    EXPECT_EQ(extension_->ceInstance_->objects.size(), static_cast<size_t>(1));
    EXPECT_EQ(g_attachCount, 1);
    // A duplicate create must observe the existing entry under the same
    // critical section the insert used, so it is rejected without firing
    // a second onAttach.
    ret = extension_->CreateObject(MakeDocument(documentId), clientCb, TEST_CALLER_TOKEN_ID);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_DOCUMENT_ALREADY_INITIAL);
    EXPECT_EQ(extension_->ceInstance_->objects.size(), static_cast<size_t>(1));
    EXPECT_EQ(g_attachCount, 1);
}

/**
 * @tc.name CreateObject_003
 * @tc.desc Test create-close-recreate lifecycle of one documentId (bug10 core flow)
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, CreateObject_003, TestSize.Level1)
{
    ResetEvents();
    SetupInstance(*this);
    Stub stub;
    stub.set(ADDR(&IPCSkeleton::GetCallingUid), MockGetCallingUid);
    const std::string documentId = "create_close_recreate_doc";
    sptr<IObjectEditorClientCallback> clientCb = nullptr;
    bool isAllObjectsRemoved = false;
    ErrCode ret = extension_->CreateObject(MakeDocument(documentId), clientCb, TEST_CALLER_TOKEN_ID);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_OK);
    EXPECT_EQ(g_attachCount, 1);
    ret = extension_->Close(documentId, isAllObjectsRemoved, TEST_CALLER_TOKEN_ID);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_OK);
    EXPECT_TRUE(extension_->ceInstance_->objects.empty());
    EXPECT_TRUE(isAllObjectsRemoved);
    EXPECT_EQ(g_detachCount, 1);
    // After Close, creating the same documentId again must succeed with a
    // fresh attach; before the bug10 fix a Close racing the second create
    // could fire onDetach after that onAttach.
    ret = extension_->CreateObject(MakeDocument(documentId), clientCb, TEST_CALLER_TOKEN_ID);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_OK);
    EXPECT_EQ(extension_->ceInstance_->objects.size(), static_cast<size_t>(1));
    EXPECT_EQ(g_attachCount, 2);
    EXPECT_EQ(g_detachCount, 1);
    ret = extension_->Close(documentId, isAllObjectsRemoved, TEST_CALLER_TOKEN_ID);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_OK);
    EXPECT_EQ(g_detachCount, 2);
    EXPECT_TRUE(extension_->ceInstance_->objects.empty());
}

/**
 * @tc.name CreateObject_004
 * @tc.desc Test CreateObject rollback erases only the object it inserted
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, CreateObject_004, TestSize.Level1)
{
    ResetEvents();
    SetupInstance(*this);
    const std::string documentId = "create_object_rollback_doc";
    sptr<IObjectEditorClientCallback> clientCb = nullptr;
    // CREATE_BY_FILE without an onWriteToDataStreamFunc registered by the
    // attach callback takes the rollback path.
    ErrCode ret = extension_->CreateObject(
        MakeDocument(documentId, ObjectEditor::OperateType::CREATE_BY_FILE), clientCb, TEST_CALLER_TOKEN_ID);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_CALLBACK_NULL);
    EXPECT_TRUE(extension_->ceInstance_->objects.empty());
    EXPECT_EQ(g_attachCount, 1);
    EXPECT_EQ(g_detachCount, 0);
}

/**
 * @tc.name CreateObject_005
 * @tc.desc Stress concurrent CreateObject and Close on one documentId (bug10)
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, CreateObject_005, TestSize.Level1)
{
    ResetEvents();
    SetupInstance(*this);
    Stub stub;
    stub.set(ADDR(&IPCSkeleton::GetCallingUid), MockGetCallingUid);
    const std::string documentId = "create_close_stress_doc";
    sptr<IObjectEditorClientCallback> clientCb = nullptr;
    std::atomic<int32_t> okCount = {0};
    for (int i = 0; i < CREATE_CLOSE_STRESS_ROUNDS; ++i) {
        std::thread creator([this, &documentId, &clientCb, &okCount]() {
            if (extension_->CreateObject(MakeDocument(documentId), clientCb, TEST_CALLER_TOKEN_ID) ==
                ObjectorEditorExtensionErrCode::EXTENSION_OK) {
                okCount.fetch_add(1);
            }
        });
        std::thread closer([this, &documentId]() {
            bool isAllObjectsRemoved = false;
            extension_->Close(documentId, isAllObjectsRemoved, TEST_CALLER_TOKEN_ID);
        });
        creator.join();
        closer.join();
    }
    // Every successful CreateObject inserted exactly one object and fired
    // exactly one onAttach; with the default UNKNOWN operateType the
    // rollback path never runs, so attach events == successful creates.
    EXPECT_EQ(g_attachCount, okCount.load());
    // onDetach may only fire for an object that was inserted (and therefore
    // attached): an object detached more times than attached would mean an
    // erase won a race against the create that owns the map entry (bug10).
    for (const auto &entry : g_detachPerObject) {
        auto iter = g_attachPerObject.find(entry.first);
        ASSERT_NE(iter, g_attachPerObject.end());
        EXPECT_GE(iter->second, entry.second);
    }
    EXPECT_LE(g_detachCount, g_attachCount);
}

/**
 * @tc.name Destructor_001
 * @tc.desc Test destructor
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, Destructor_001, TestSize.Level1)
{
    ObjectEditorExtension* extension = new ObjectEditorExtension();
    delete extension;
    EXPECT_TRUE(true);
}
}
}
}