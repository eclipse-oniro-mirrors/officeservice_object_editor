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

#ifndef OHOS_OBJECT_EDITOR_OBJECT_EDITOR_EXTENSION_CONNECT_STUB_H
#define OHOS_OBJECT_EDITOR_OBJECT_EDITOR_EXTENSION_CONNECT_STUB_H

#include <memory>
#include "object_editor_extension_stub.h"

namespace OHOS {
namespace AbilityRuntime {

class ObjectEditorExtension;

/**
 * @brief The IPC stub handed to AMS/SA on ObjectEditorExtension::OnConnect.
 *
 * Ownership invariant: the extension object is managed exclusively by the runtime's std::shared_ptr chain
 * (ExtensionAbilityThread::currentExtension_ + ExtensionImpl::extension_),
 * while this stub follows the binder driver's RefBase strong-count lifecycle
 * (BR_ACQUIRE/BR_RELEASE -> IncStrongRef/DecStrongRef -> delete this when
 * the SA releases its proxy). Handing the extension object itself out as the
 * stub gives it two independent owners: the binder side deletes it while the
 * runtime still holds shared_ptr references, and the later final release
 * deletes freed memory (double delete, cppcrash in ~ExtensionImpl). This stub
 * is therefore a separate object that only forwards calls through a
 * weak_ptr: if AMS cleans the ability before the SA drops the proxy, every
 * call degrades to a clean EXTENSION_NULL_POINTER instead of touching freed
 * memory.
 */
class ObjectEditorExtensionConnectStub : public ObjectEditor::ObjectEditorExtensionStub {
public:
    explicit ObjectEditorExtensionConnectStub(const std::weak_ptr<ObjectEditorExtension> &extension);
    virtual ~ObjectEditorExtensionConnectStub();

    ErrCode GetSnapshot(const std::string &documentId) override;
    ErrCode DoEdit(const std::string &documentId) override;
    ErrCode GetEditStatus(const std::string &documentId, bool *isEditing, bool *isModified) override;
    ErrCode GetCapability(const std::string &documentId, uint32_t *bitmask) override;
    ErrCode Close(const std::string &documentId, bool &isAllObjectsRemoved, uint32_t callerTokenId) override;
    ErrCode GetExtensionEditStatus(bool &isEditing) override;
    ErrCode Initial(std::unique_ptr<ObjectEditor::ObjectEditorDocument> document,
        const sptr<ObjectEditor::IObjectEditorClientCallback> &clientCb, uint32_t callerTokenId) override;
    int32_t CallbackEnter(uint32_t code) override;
    int32_t CallbackExit(uint32_t code, int32_t result) override;

private:
    std::weak_ptr<ObjectEditorExtension> extension_;
};

} // namespace AbilityRuntime
} // namespace OHOS
#endif // OHOS_OBJECT_EDITOR_OBJECT_EDITOR_EXTENSION_CONNECT_STUB_H
