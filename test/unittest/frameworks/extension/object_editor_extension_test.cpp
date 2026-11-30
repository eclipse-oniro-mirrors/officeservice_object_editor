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
#include "content_embed_common.h"
#include "content_embed_extension.h"
#include "hilog_object_editor.h"
#include "ipc_skeleton.h"
#include "native_object_editor_types.h"
#include "stub.h"
#define private public
#include "object_editor_extension.h"
#undef private
#include "object_editor_extension_connect_stub.h"
#include "want.h"
#include "ability_info.h"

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
// Test constants for regression tests: CreateObject's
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

// Test callbacks for: the object-level Register C APIs
// race the extension-side readers. These callbacks only touch atomics so the
// register/write thread and the reader thread can interleave freely.
std::atomic<int32_t> g_testCapabilityCalls = {0};
std::atomic<int32_t> g_testSnapshotCalls = {0};
std::atomic<int32_t> g_testDoEditCalls = {0};

void TestFullCapabilityFunc(ContentEmbed_ObjectHandle object, uint32_t *bitmask)
{
    (void)object;
    if (bitmask != nullptr) {
        *bitmask = CE_CAPABILITY_SUPPORT_SNAPSHOT | CE_CAPABILITY_SUPPORT_DO_EDIT;
    }
    g_testCapabilityCalls.fetch_add(1, std::memory_order_relaxed);
}

void TestSnapshotFunc(ContentEmbed_ObjectHandle object)
{
    (void)object;
    g_testSnapshotCalls.fetch_add(1, std::memory_order_relaxed);
}

void TestDoEditFunc(ContentEmbed_ObjectHandle object)
{
    (void)object;
    g_testDoEditCalls.fetch_add(1, std::memory_order_relaxed);
}

// Test callbacks: same race family on the other
// four object-level fields.
std::atomic<int32_t> g_testEditStatusCalls = {0};
std::atomic<int32_t> g_testWriteCalls = {0};

void TestEditStatusFunc(ContentEmbed_ObjectHandle object, bool *isEditing, bool *isModified)
{
    (void)object;
    if (isEditing != nullptr) {
        *isEditing = true;
    }
    if (isModified != nullptr) {
        *isModified = false;
    }
    g_testEditStatusCalls.fetch_add(1, std::memory_order_relaxed);
}

void TestWriteToDataStreamFunc(ContentEmbed_ObjectHandle object)
{
    (void)object;
    g_testWriteCalls.fetch_add(1, std::memory_order_relaxed);
}

// Slot handing the freshly published object from the attach callback (which
// runs outside objectsMutex in CreateObject) to the registerer thread: the
// shared_ptr pin keeps the registerer's handle valid even if the create
// rolls back and erases the map entry.
std::mutex g_testSlotMutex;
std::shared_ptr<ContentEmbed_Object> g_testObjectSlot = nullptr;

void TestAttachPinsObject(ContentEmbed_ExtensionInstanceHandle instance, ContentEmbed_ObjectHandle object)
{
    (void)object;
    std::shared_ptr<ContentEmbed_Object> pinned;
    {
        std::lock_guard<std::mutex> mapLock(instance->objectsMutex);
        for (auto &entry : instance->objects) {
            if (entry.second.get() == object) {
                pinned = entry.second;
                break;
            }
        }
    }
    std::lock_guard<std::mutex> lock(g_testSlotMutex);
    g_testObjectSlot = pinned;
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
 * @tc.desc Test create-close-recreate lifecycle of one documentId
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
    // fresh attach; before the fix a Close racing the second create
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
 * @tc.desc Stress concurrent CreateObject and Close on one documentId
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
    // erase won a race against the create that owns the map entry.
    for (const auto &entry : g_detachPerObject) {
        auto iter = g_attachPerObject.find(entry.first);
        ASSERT_NE(iter, g_attachPerObject.end());
        EXPECT_GE(iter->second, entry.second);
    }
    EXPECT_LE(g_detachCount, g_attachCount);
}

/**
 * @tc.name GetCapability_ConcurrentRegister_001
 * @tc.desc RegisterOnGetCapabilityFunc (locked write) racing GetCapability
 *          (locked snapshot + outside call) must not lose a dispatch or
 *          observe a torn callback pointer.
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, GetCapability_ConcurrentRegister_001, TestSize.Level1)
{
    ResetEvents();
    SetupInstance(*this);
    Stub stub;
    stub.set(ADDR(&IPCSkeleton::GetCallingUid), MockGetCallingUid);
    const std::string documentId = "Test_capability_register_doc";
    sptr<IObjectEditorClientCallback> clientCb = nullptr;
    ASSERT_EQ(extension_->CreateObject(MakeDocument(documentId), clientCb, TEST_CALLER_TOKEN_ID),
        ObjectorEditorExtensionErrCode::EXTENSION_OK);
    std::shared_ptr<ContentEmbed_Object> object = extension_->ceInstance_->objects[documentId];
    ASSERT_NE(object, nullptr);
    g_testCapabilityCalls.store(0);
    // Pre-register so the field never holds null during the race: with the
    // locked write/snapshot pairing every reader must observe the callback
    // and succeed (an unlocked write could yield a torn/NULL read -> the
    // pre-fix code returned CALLBACK_NULL or crashed).
    ASSERT_EQ(OH_ContentEmbed_Extension_RegisterOnGetCapabilityFunc(object.get(), TestFullCapabilityFunc),
        CE_ERR_OK);
    constexpr int32_t rounds = 200;
    std::atomic<int32_t> okCount = {0};
    std::thread registerer([&object]() {
        for (int32_t i = 0; i < rounds; ++i) {
            OH_ContentEmbed_Extension_RegisterOnGetCapabilityFunc(object.get(), TestFullCapabilityFunc);
        }
    });
    std::thread caller([this, &documentId, &okCount]() {
        uint32_t bitmask = 0;
        for (int32_t i = 0; i < rounds; ++i) {
            if (extension_->GetCapability(documentId, &bitmask) ==
                ObjectorEditorExtensionErrCode::EXTENSION_OK) {
                okCount.fetch_add(1, std::memory_order_relaxed);
            }
        }
    });
    registerer.join();
    caller.join();
    EXPECT_EQ(okCount.load(), rounds);
    EXPECT_EQ(g_testCapabilityCalls.load(), rounds);
}

/**
 * @tc.name GetSnapshot_ConcurrentRegisterCapability_001
 * @tc.desc RegisterOnGetCapabilityFunc racing GetSnapshot's capability
 *          snapshot+call: every dispatch must see the callback (Test)
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, GetSnapshot_ConcurrentRegisterCapability_001, TestSize.Level1)
{
    ResetEvents();
    SetupInstance(*this);
    Stub stub;
    stub.set(ADDR(&IPCSkeleton::GetCallingUid), MockGetCallingUid);
    const std::string documentId = "Test_snapshot_register_doc";
    sptr<IObjectEditorClientCallback> clientCb = nullptr;
    ASSERT_EQ(extension_->CreateObject(MakeDocument(documentId), clientCb, TEST_CALLER_TOKEN_ID),
        ObjectorEditorExtensionErrCode::EXTENSION_OK);
    std::shared_ptr<ContentEmbed_Object> object = extension_->ceInstance_->objects[documentId];
    ASSERT_NE(object, nullptr);
    ASSERT_EQ(OH_ContentEmbed_Extension_RegisterOnGetSnapshotFunc(object.get(), TestSnapshotFunc), CE_ERR_OK);
    ASSERT_EQ(OH_ContentEmbed_Extension_RegisterOnGetCapabilityFunc(object.get(), TestFullCapabilityFunc),
        CE_ERR_OK);
    g_testCapabilityCalls.store(0);
    g_testSnapshotCalls.store(0);
    constexpr int32_t rounds = 200;
    std::atomic<int32_t> okCount = {0};
    std::thread registerer([&object]() {
        for (int32_t i = 0; i < rounds; ++i) {
            OH_ContentEmbed_Extension_RegisterOnGetCapabilityFunc(object.get(), TestFullCapabilityFunc);
        }
    });
    std::thread caller([this, &documentId, &okCount]() {
        for (int32_t i = 0; i < rounds; ++i) {
            if (extension_->GetSnapshot(documentId) == ObjectorEditorExtensionErrCode::EXTENSION_OK) {
                okCount.fetch_add(1, std::memory_order_relaxed);
            }
        }
    });
    registerer.join();
    caller.join();
    EXPECT_EQ(okCount.load(), rounds);
    EXPECT_EQ(g_testSnapshotCalls.load(), rounds);
    EXPECT_EQ(g_testCapabilityCalls.load(), rounds);
}

/**
 * @tc.name DoEdit_ConcurrentRegisterCapability_001
 * @tc.desc RegisterOnGetCapabilityFunc racing DoEdit's capability
 *          snapshot+call: every dispatch must see the callback (Test)
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, DoEdit_ConcurrentRegisterCapability_001, TestSize.Level1)
{
    ResetEvents();
    SetupInstance(*this);
    Stub stub;
    stub.set(ADDR(&IPCSkeleton::GetCallingUid), MockGetCallingUid);
    const std::string documentId = "Test_doedit_register_doc";
    sptr<IObjectEditorClientCallback> clientCb = nullptr;
    ASSERT_EQ(extension_->CreateObject(MakeDocument(documentId), clientCb, TEST_CALLER_TOKEN_ID),
        ObjectorEditorExtensionErrCode::EXTENSION_OK);
    std::shared_ptr<ContentEmbed_Object> object = extension_->ceInstance_->objects[documentId];
    ASSERT_NE(object, nullptr);
    ASSERT_EQ(OH_ContentEmbed_Extension_RegisterOnDoEditFunc(object.get(), TestDoEditFunc), CE_ERR_OK);
    ASSERT_EQ(OH_ContentEmbed_Extension_RegisterOnGetCapabilityFunc(object.get(), TestFullCapabilityFunc),
        CE_ERR_OK);
    g_testCapabilityCalls.store(0);
    g_testDoEditCalls.store(0);
    constexpr int32_t rounds = 200;
    std::atomic<int32_t> okCount = {0};
    std::thread registerer([&object]() {
        for (int32_t i = 0; i < rounds; ++i) {
            OH_ContentEmbed_Extension_RegisterOnGetCapabilityFunc(object.get(), TestFullCapabilityFunc);
        }
    });
    std::thread caller([this, &documentId, &okCount]() {
        for (int32_t i = 0; i < rounds; ++i) {
            if (extension_->DoEdit(documentId) == ObjectorEditorExtensionErrCode::EXTENSION_OK) {
                okCount.fetch_add(1, std::memory_order_relaxed);
            }
        }
    });
    registerer.join();
    caller.join();
    EXPECT_EQ(okCount.load(), rounds);
    EXPECT_EQ(g_testDoEditCalls.load(), rounds);
    EXPECT_EQ(g_testCapabilityCalls.load(), rounds);
}

/**
 * @tc.name GetSnapshot_ConcurrentRegisterSnapshotFunc_001
 * @tc.desc RegisterOnGetSnapshotFunc (locked write) racing GetSnapshot's
 *          snapshot+call must not lose a dispatch or tear the pointer (Test)
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, GetSnapshot_ConcurrentRegisterSnapshotFunc_001, TestSize.Level1)
{
    ResetEvents();
    SetupInstance(*this);
    Stub stub;
    stub.set(ADDR(&IPCSkeleton::GetCallingUid), MockGetCallingUid);
    const std::string documentId = "Test_snapshot_register_doc";
    sptr<IObjectEditorClientCallback> clientCb = nullptr;
    ASSERT_EQ(extension_->CreateObject(MakeDocument(documentId), clientCb, TEST_CALLER_TOKEN_ID),
        ObjectorEditorExtensionErrCode::EXTENSION_OK);
    std::shared_ptr<ContentEmbed_Object> object = extension_->ceInstance_->objects[documentId];
    ASSERT_NE(object, nullptr);
    ASSERT_EQ(OH_ContentEmbed_Extension_RegisterOnGetSnapshotFunc(object.get(), TestSnapshotFunc), CE_ERR_OK);
    ASSERT_EQ(OH_ContentEmbed_Extension_RegisterOnGetCapabilityFunc(object.get(), TestFullCapabilityFunc),
        CE_ERR_OK);
    g_testSnapshotCalls.store(0);
    constexpr int32_t rounds = 200;
    std::atomic<int32_t> okCount = {0};
    std::thread registerer([&object]() {
        for (int32_t i = 0; i < rounds; ++i) {
            OH_ContentEmbed_Extension_RegisterOnGetSnapshotFunc(object.get(), TestSnapshotFunc);
        }
    });
    std::thread caller([this, &documentId, &okCount]() {
        for (int32_t i = 0; i < rounds; ++i) {
            if (extension_->GetSnapshot(documentId) == ObjectorEditorExtensionErrCode::EXTENSION_OK) {
                okCount.fetch_add(1, std::memory_order_relaxed);
            }
        }
    });
    registerer.join();
    caller.join();
    EXPECT_EQ(okCount.load(), rounds);
    EXPECT_EQ(g_testSnapshotCalls.load(), rounds);
}

/**
 * @tc.name DoEdit_ConcurrentRegisterDoEditFunc_001
 * @tc.desc RegisterOnDoEditFunc (locked write) racing DoEdit's snapshot+call
 *          must not lose a dispatch or tear the pointer (Test)
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, DoEdit_ConcurrentRegisterDoEditFunc_001, TestSize.Level1)
{
    ResetEvents();
    SetupInstance(*this);
    Stub stub;
    stub.set(ADDR(&IPCSkeleton::GetCallingUid), MockGetCallingUid);
    const std::string documentId = "Test_doedit_register_doc";
    sptr<IObjectEditorClientCallback> clientCb = nullptr;
    ASSERT_EQ(extension_->CreateObject(MakeDocument(documentId), clientCb, TEST_CALLER_TOKEN_ID),
        ObjectorEditorExtensionErrCode::EXTENSION_OK);
    std::shared_ptr<ContentEmbed_Object> object = extension_->ceInstance_->objects[documentId];
    ASSERT_NE(object, nullptr);
    ASSERT_EQ(OH_ContentEmbed_Extension_RegisterOnDoEditFunc(object.get(), TestDoEditFunc), CE_ERR_OK);
    ASSERT_EQ(OH_ContentEmbed_Extension_RegisterOnGetCapabilityFunc(object.get(), TestFullCapabilityFunc),
        CE_ERR_OK);
    g_testDoEditCalls.store(0);
    constexpr int32_t rounds = 200;
    std::atomic<int32_t> okCount = {0};
    std::thread registerer([&object]() {
        for (int32_t i = 0; i < rounds; ++i) {
            OH_ContentEmbed_Extension_RegisterOnDoEditFunc(object.get(), TestDoEditFunc);
        }
    });
    std::thread caller([this, &documentId, &okCount]() {
        for (int32_t i = 0; i < rounds; ++i) {
            if (extension_->DoEdit(documentId) == ObjectorEditorExtensionErrCode::EXTENSION_OK) {
                okCount.fetch_add(1, std::memory_order_relaxed);
            }
        }
    });
    registerer.join();
    caller.join();
    EXPECT_EQ(okCount.load(), rounds);
    EXPECT_EQ(g_testDoEditCalls.load(), rounds);
}

/**
 * @tc.name GetEditStatus_ConcurrentRegister_001
 * @tc.desc RegisterOnGetEditStatusFunc (locked write) racing GetEditStatus's
 *          snapshot+call must not lose a dispatch or tear the pointer (Test)
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, GetEditStatus_ConcurrentRegister_001, TestSize.Level1)
{
    ResetEvents();
    SetupInstance(*this);
    Stub stub;
    stub.set(ADDR(&IPCSkeleton::GetCallingUid), MockGetCallingUid);
    const std::string documentId = "Test_editstatus_register_doc";
    sptr<IObjectEditorClientCallback> clientCb = nullptr;
    ASSERT_EQ(extension_->CreateObject(MakeDocument(documentId), clientCb, TEST_CALLER_TOKEN_ID),
        ObjectorEditorExtensionErrCode::EXTENSION_OK);
    std::shared_ptr<ContentEmbed_Object> object = extension_->ceInstance_->objects[documentId];
    ASSERT_NE(object, nullptr);
    g_testEditStatusCalls.store(0);
    ASSERT_EQ(OH_ContentEmbed_Extension_RegisterOnGetEditStatusFunc(object.get(), TestEditStatusFunc), CE_ERR_OK);
    constexpr int32_t rounds = 200;
    std::atomic<int32_t> okCount = {0};
    std::thread registerer([&object]() {
        for (int32_t i = 0; i < rounds; ++i) {
            OH_ContentEmbed_Extension_RegisterOnGetEditStatusFunc(object.get(), TestEditStatusFunc);
        }
    });
    std::thread caller([this, &documentId, &okCount]() {
        bool isEditing = false;
        bool isModified = false;
        for (int32_t i = 0; i < rounds; ++i) {
            if (extension_->GetEditStatus(documentId, &isEditing, &isModified) ==
                ObjectorEditorExtensionErrCode::EXTENSION_OK) {
                okCount.fetch_add(1, std::memory_order_relaxed);
            }
        }
    });
    registerer.join();
    caller.join();
    EXPECT_EQ(okCount.load(), rounds);
    EXPECT_EQ(g_testEditStatusCalls.load(), rounds);
}

/**
 * @tc.name GetExtensionEditStatus_ConcurrentRegister_001
 * @tc.desc RegisterOnGetEditStatusFunc racing the map-wide snapshot in
 *          GetExtensionEditStatus: every dispatch must see the callback (Test)
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, GetExtensionEditStatus_ConcurrentRegister_001, TestSize.Level1)
{
    ResetEvents();
    SetupInstance(*this);
    Stub stub;
    stub.set(ADDR(&IPCSkeleton::GetCallingUid), MockGetCallingUid);
    const std::string documentId = "Test_ext_editstatus_doc";
    sptr<IObjectEditorClientCallback> clientCb = nullptr;
    ASSERT_EQ(extension_->CreateObject(MakeDocument(documentId), clientCb, TEST_CALLER_TOKEN_ID),
        ObjectorEditorExtensionErrCode::EXTENSION_OK);
    std::shared_ptr<ContentEmbed_Object> object = extension_->ceInstance_->objects[documentId];
    ASSERT_NE(object, nullptr);
    g_testEditStatusCalls.store(0);
    ASSERT_EQ(OH_ContentEmbed_Extension_RegisterOnGetEditStatusFunc(object.get(), TestEditStatusFunc), CE_ERR_OK);
    constexpr int32_t rounds = 200;
    std::atomic<int32_t> okCount = {0};
    std::thread registerer([&object]() {
        for (int32_t i = 0; i < rounds; ++i) {
            OH_ContentEmbed_Extension_RegisterOnGetEditStatusFunc(object.get(), TestEditStatusFunc);
        }
    });
    std::thread caller([this, &okCount]() {
        bool isEditing = false;
        for (int32_t i = 0; i < rounds; ++i) {
            if (extension_->GetExtensionEditStatus(isEditing) ==
                ObjectorEditorExtensionErrCode::EXTENSION_OK) {
                okCount.fetch_add(1, std::memory_order_relaxed);
            }
        }
    });
    registerer.join();
    caller.join();
    EXPECT_EQ(okCount.load(), rounds);
    // The callback is pre-registered, so every dispatch must have observed
    // it: a lost callback means the map-wide snapshot skipped a live object.
    EXPECT_EQ(g_testEditStatusCalls.load(), rounds);
}

/**
 * @tc.name CreateObject_ConcurrentRegisterWriteToDataStream_001
 * @tc.desc RegisterOnWriteToDataStreamFunc racing CreateObject's
 *          snapshot+call: every successful create invokes the callback
 *          exactly once; every rollback invokes nothing (Test)
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, CreateObject_ConcurrentRegisterWriteToDataStream_001, TestSize.Level1)
{
    ResetEvents();
    SetupInstance(*this);
    // Custom attach: pin the freshly published object into the shared slot
    // so the registerer's handle stays valid across a rolled-back create.
    extension_->ceInstance_->onObjectAttachFunc = TestAttachPinsObject;
    Stub stub;
    stub.set(ADDR(&IPCSkeleton::GetCallingUid), MockGetCallingUid);
    g_testWriteCalls.store(0);
    constexpr int32_t rounds = 200;
    std::atomic<int32_t> okCount = {0};
    std::atomic<int32_t> nullCount = {0};
    std::atomic<bool> stopRegistrations = {false};
    std::thread registerer([&stopRegistrations]() {
        while (!stopRegistrations.load(std::memory_order_relaxed)) {
            std::shared_ptr<ContentEmbed_Object> pinned;
            {
                std::lock_guard<std::mutex> lock(g_testSlotMutex);
                pinned = g_testObjectSlot;
            }
            if (pinned != nullptr) {
                OH_ContentEmbed_Extension_RegisterOnWriteToDataStreamFunc(pinned.get(),
                    TestWriteToDataStreamFunc);
            }
        }
    });
    for (int32_t i = 0; i < rounds; ++i) {
        std::string documentId = "Test_create_doc_" + std::to_string(i);
        ErrCode ret = extension_->CreateObject(
            MakeDocument(documentId, ObjectEditor::OperateType::CREATE_BY_FILE), nullptr, TEST_CALLER_TOKEN_ID);
        if (ret == ObjectorEditorExtensionErrCode::EXTENSION_OK) {
            okCount.fetch_add(1, std::memory_order_relaxed);
        } else if (ret == ObjectorEditorExtensionErrCode::EXTENSION_CALLBACK_NULL) {
            nullCount.fetch_add(1, std::memory_order_relaxed);
        } else {
            ADD_FAILURE() << "unexpected CreateObject ret: " << ret;
        }
    }
    stopRegistrations.store(true);
    registerer.join();
    {
        std::lock_guard<std::mutex> lock(g_testSlotMutex);
        g_testObjectSlot = nullptr;
    }
    // Both outcomes are legal per round (the registerer may or may not have
    // published before the create's snapshot), but their total is exact and
    // each successful create invoked the write callback exactly once.
    EXPECT_EQ(okCount.load() + nullCount.load(), rounds);
    EXPECT_EQ(g_testWriteCalls.load(), okCount.load());
    // Objects that stayed (ok path) remain in the map; rolled-back ones were
    // erased under the same lock.
    EXPECT_EQ(extension_->ceInstance_->objects.size(), static_cast<size_t>(okCount.load()));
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

/**
 * @tc.name OnConnect_001
 * @tc.desc OnConnect must return a dedicated connect stub wired to this
 *          extension; IPC through the stub must reach the extension
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, OnConnect_001, TestSize.Level1)
{
    ResetEvents();
    SetupInstance(*this);
    Stub stub;
    stub.set(ADDR(&IPCSkeleton::GetCallingUid), MockGetCallingUid);
    // The platform base Extension::OnConnect logs abilityInfo_->name and the
    // fixture never runs Init, so seed the member the runtime would set.
    extension_->abilityInfo_ = std::make_shared<AppExecFwk::AbilityInfo>();
    AAFwk::Want want;
    want.SetParam("clientPid", 0);
    sptr<IRemoteObject> remote = extension_->OnConnect(want);
    ASSERT_NE(remote, nullptr);
    // IRemoteObject is a unique public base of the connect stub, so the
    // static downcast only recovers the pointer adjustment.
    auto *connectStub = static_cast<ObjectEditorExtensionConnectStub *>(remote.GetRefPtr());
    ASSERT_NE(connectStub, nullptr);
    // With a live extension the stub forwards GetExtensionEditStatus to the
    // extension, which returns EXTENSION_OK for an empty objects map.
    bool isEditing = true;
    ErrCode ret = connectStub->GetExtensionEditStatus(isEditing);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_OK);
    // CallbackEnter/CallbackExit also forward while the extension is alive.
    EXPECT_EQ(connectStub->CallbackEnter(0), ObjectorEditorExtensionErrCode::EXTENSION_OK);
    EXPECT_EQ(connectStub->CallbackExit(0, ObjectorEditorExtensionErrCode::EXTENSION_OK),
        ObjectorEditorExtensionErrCode::EXTENSION_OK);
}

/**
 * @tc.name OnConnect_002
 * @tc.desc A binder-held stub may outlive the extension (AMS cleans the
 *          ability while the SA still holds the proxy); calls through the
 *          stub must then return a clean error, never touch freed memory.
 *          Regression for the extension-process cppcrash: handing out the
 *          extension object itself gave it two owners (runtime shared_ptr +
 *          binder RefBase strong count) and a double delete.
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, OnConnect_002, TestSize.Level1)
{
    // The platform base Extension::OnConnect logs abilityInfo_->name and the
    // fixture never runs Init, so seed the member the runtime would set.
    extension_->abilityInfo_ = std::make_shared<AppExecFwk::AbilityInfo>();
    AAFwk::Want want;
    want.SetParam("clientPid", 0);
    sptr<IRemoteObject> remote = extension_->OnConnect(want);
    ASSERT_NE(remote, nullptr);
    auto *connectStub = static_cast<ObjectEditorExtensionConnectStub *>(remote.GetRefPtr());
    ASSERT_NE(connectStub, nullptr);
    // Destroy the extension as HandleCleanAbility does (release the last
    // shared_ptr). The stub holds only a weak_ptr, so it survives.
    extension_ = nullptr;
    bool isEditing = true;
    ErrCode ret = connectStub->GetExtensionEditStatus(isEditing);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER);
    ret = connectStub->GetSnapshot("doc_after_death");
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER);
    // Initial must reject without dereferencing the extension.
    ret = connectStub->Initial(MakeDocument("doc_after_death"), nullptr, TEST_CALLER_TOKEN_ID);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER);
    // CallbackEnter still allows dispatch (the business forward reports the
    // error) and CallbackExit passes the result through unchanged.
    EXPECT_EQ(connectStub->CallbackEnter(0), ERR_NONE);
    EXPECT_EQ(connectStub->CallbackExit(0, 42), 42);
}

/**
 * @tc.name OnConnect_003
 * @tc.desc Initial through the stub forwards the unique_ptr document and
 *          preserves the extension's error semantics
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorExtensionTest, OnConnect_003, TestSize.Level1)
{
    sptr<ObjectEditorExtensionConnectStub> connectStub =
        sptr<ObjectEditorExtensionConnectStub>::MakeSptr(extension_);
    ASSERT_NE(connectStub, nullptr);
    // The fixture never loads a module, so a forwarded Initial reports
    // EXTENSION_MODULE_LOAD_FAILED exactly as a direct call would.
    ErrCode ret = connectStub->Initial(MakeDocument("fwd_initial_doc"), nullptr, TEST_CALLER_TOKEN_ID);
    EXPECT_EQ(ret, ObjectorEditorExtensionErrCode::EXTENSION_MODULE_LOAD_FAILED);
}
}
}
}