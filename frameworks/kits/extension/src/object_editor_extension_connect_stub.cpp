/*
 * Copyright (c) Huawei Device Co., Ltd. 2026-2026. All rights reserved.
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

#include "object_editor_extension_connect_stub.h"

#include "hilog_object_editor.h"
#include "object_editor_err_code.h"
#include "object_editor_extension.h"

namespace OHOS {
namespace AbilityRuntime {
// LCOV_EXCL_START
using namespace OHOS::ObjectEditor;

ObjectEditorExtensionConnectStub::ObjectEditorExtensionConnectStub(
    const std::weak_ptr<ObjectEditorExtension> &extension)
    : extension_(extension)
{
}

ObjectEditorExtensionConnectStub::~ObjectEditorExtensionConnectStub()
{
    OBJECT_EDITOR_LOGD(ObjectEditorDomain::EXTENSION, "in");
}

ErrCode ObjectEditorExtensionConnectStub::GetSnapshot(const std::string &documentId)
{
    // The per-call lock pins the extension for the whole forwarded call, so
    // the object cannot be destroyed under the call by HandleCleanAbility.
    auto extension = extension_.lock();
    if (extension == nullptr) {
        OBJECT_EDITOR_LOGW(ObjectEditorDomain::EXTENSION, "extension already destroyed");
        return ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER;
    }
    return extension->GetSnapshot(documentId);
}

ErrCode ObjectEditorExtensionConnectStub::DoEdit(const std::string &documentId)
{
    auto extension = extension_.lock();
    if (extension == nullptr) {
        OBJECT_EDITOR_LOGW(ObjectEditorDomain::EXTENSION, "extension already destroyed");
        return ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER;
    }
    return extension->DoEdit(documentId);
}

ErrCode ObjectEditorExtensionConnectStub::GetEditStatus(const std::string &documentId, bool *isEditing,
    bool *isModified)
{
    auto extension = extension_.lock();
    if (extension == nullptr) {
        OBJECT_EDITOR_LOGW(ObjectEditorDomain::EXTENSION, "extension already destroyed");
        return ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER;
    }
    return extension->GetEditStatus(documentId, isEditing, isModified);
}

ErrCode ObjectEditorExtensionConnectStub::GetCapability(const std::string &documentId, uint32_t *bitmask)
{
    auto extension = extension_.lock();
    if (extension == nullptr) {
        OBJECT_EDITOR_LOGW(ObjectEditorDomain::EXTENSION, "extension already destroyed");
        return ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER;
    }
    return extension->GetCapability(documentId, bitmask);
}

ErrCode ObjectEditorExtensionConnectStub::Close(const std::string &documentId, bool &isAllObjectsRemoved,
    uint32_t callerTokenId)
{
    auto extension = extension_.lock();
    if (extension == nullptr) {
        OBJECT_EDITOR_LOGW(ObjectEditorDomain::EXTENSION, "extension already destroyed");
        return ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER;
    }
    return extension->Close(documentId, isAllObjectsRemoved, callerTokenId);
}

ErrCode ObjectEditorExtensionConnectStub::GetExtensionEditStatus(bool &isEditing)
{
    // Mirror the extension's live path, which resets the out param first.
    isEditing = false;
    auto extension = extension_.lock();
    if (extension == nullptr) {
        OBJECT_EDITOR_LOGW(ObjectEditorDomain::EXTENSION, "extension already destroyed");
        return ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER;
    }
    return extension->GetExtensionEditStatus(isEditing);
}

ErrCode ObjectEditorExtensionConnectStub::Initial(std::unique_ptr<ObjectEditor::ObjectEditorDocument> document,
    const sptr<ObjectEditor::IObjectEditorClientCallback> &clientCb, uint32_t callerTokenId)
{
    auto extension = extension_.lock();
    if (extension == nullptr) {
        OBJECT_EDITOR_LOGW(ObjectEditorDomain::EXTENSION, "extension already destroyed");
        return ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER;
    }
    return extension->Initial(std::move(document), clientCb, callerTokenId);
}

int32_t ObjectEditorExtensionConnectStub::CallbackEnter(uint32_t code)
{
    auto extension = extension_.lock();
    if (extension == nullptr) {
        // Keep dispatch going: the business forward reports
        // EXTENSION_NULL_POINTER for every command.
        return ERR_NONE;
    }
    return extension->CallbackEnter(code);
}

int32_t ObjectEditorExtensionConnectStub::CallbackExit(uint32_t code, int32_t result)
{
    auto extension = extension_.lock();
    if (extension == nullptr) {
        return result;
    }
    return extension->CallbackExit(code, result);
}
// LCOV_EXCL_STOP
} // namespace AbilityRuntime
} // namespace OHOS
