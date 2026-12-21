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

#include "object_editor_extension.h"

#include "ability_loader.h"
#include "configuration_utils.h"
#include "connection_manager.h"
#include "hilog_object_editor.h"
#include "object_editor_extension_connect_stub.h"
#include "object_editor_extension_context.h"
#include "runtime.h"
#include "system_ability_definition.h"
#include "object_editor_extension_ability_stub.h"
#include "iservice_registry.h"
#include "want_manager.h"
#include "native_runtime.h"

namespace OHOS {
namespace AbilityRuntime {
// LCOV_EXCL_START
using namespace OHOS::AppExecFwk;
using namespace OHOS::ObjectEditor;
namespace {
constexpr int32_t OESA_UID = 7061;
}

ObjectEditorExtension *ObjectEditorExtension::Create(
    const std::unique_ptr<Runtime> &runtime)
{
    OBJECT_EDITOR_LOGD(ObjectEditorDomain::EXTENSION, "in");
    if (runtime == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "runtime is null");
    }
    return new ObjectEditorExtension();
}

void ObjectEditorExtension::Init(const std::shared_ptr<AbilityLocalRecord> &record,
                                 const std::shared_ptr<OHOSApplication> &application,
                                 std::shared_ptr<AbilityHandler> &handler, const sptr<IRemoteObject> &token)
{
    OBJECT_EDITOR_LOGD(ObjectEditorDomain::EXTENSION, "in");
    ExtensionBase<ObjectEditorExtensionContext>::Init(record, application, handler, token);

    ceInstance_ = std::make_shared<struct ContentEmbed_ExtensionInstance>();
    if (ceInstance_ == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "fail to create ceInstance");
        return;
    }
    ceInstance_->extension = weak_from_this(); // Base class extension

    ceContext_ = std::make_shared<struct ContentEmbed_ExtensionContext>();
    if (ceContext_ == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "fail to create ceContext");
        return;
    }
    auto context = GetContext();
    if (context) {
        ceContext_->context = context->weak_from_this();
    }

    std::string srcPath;
    GetSrcPath(srcPath);
    if (srcPath.empty()) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "fail to get srcPath");
        return;
    }

    if (Extension::abilityInfo_ == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "abilityInfo_ is null");
        return;
    }
    std::string bundleModuleName(Extension::abilityInfo_->bundleName);
    std::string moduleName(Extension::abilityInfo_->moduleName);
    bundleModuleName.append("/").append(moduleName);
    std::string src = srcPath.substr(srcPath.find_last_of("/") + 1);
    moduleLoaded_ = NativeRuntime::LoadModule(bundleModuleName, src, abilityInfo_->name, *ceInstance_);
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::EXTENSION,
                       "LoadModule, bundleModuleName: %{private}s, srcPath: %{private}s, "
                       "ret: %{public}d",
                       bundleModuleName.c_str(), srcPath.c_str(), moduleLoaded_.load());
    handler_ = handler;
    ListenWindowManager();
}

std::shared_ptr<ObjectEditorExtensionContext> ObjectEditorExtension::CreateAndInitContext(
    const std::shared_ptr<AbilityLocalRecord> &record, const std::shared_ptr<OHOSApplication> &application,
    std::shared_ptr<AbilityHandler> &handler, const sptr<IRemoteObject> &token)
{
    OBJECT_EDITOR_LOGD(ObjectEditorDomain::EXTENSION, "in");
    std::shared_ptr<ObjectEditorExtensionContext> context =
        ExtensionBase<ObjectEditorExtensionContext>::CreateAndInitContext(record, application, handler, token);
    if (context == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "fail to create context");
        return context;
    }
    oeContext_ = context;
    return context;
}

void ObjectEditorExtension::GetSrcPath(std::string &srcPath)
{
    OBJECT_EDITOR_LOGD(ObjectEditorDomain::EXTENSION, "in");
    if (Extension::abilityInfo_ == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "abilityInfo_ is null");
        return;
    }
    if (!Extension::abilityInfo_->srcEntrance.empty()) {
        srcPath.append(Extension::abilityInfo_->moduleName + "/");
        srcPath.append(Extension::abilityInfo_->srcEntrance);
    }
}

void ObjectEditorExtension::ListenWindowManager()
{
    OBJECT_EDITOR_LOGD(ObjectEditorDomain::EXTENSION, "in");
    auto abilityManager = SystemAbilityManagerClient::GetInstance().GetSystemAbilityManager();
    if (abilityManager == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "failed to get SaMgr");
        return;
    }

    auto objectEditorExtension = std::static_pointer_cast<ObjectEditorExtension>(shared_from_this());
    if (objectEditorExtension == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "dynamic_cast failed");
        return;
    }
    displayListener_ = sptr<ObjectEditorExtensionDisplayListener>::MakeSptr(objectEditorExtension);
    if (displayListener_ == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "failed to create display listener");
        return;
    }
    auto listener = sptr<SystemAbilityStatusChangeListener>::MakeSptr(displayListener_);
    if (listener == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "failed to create status change listener");
        return;
    }

    auto ret = abilityManager->SubscribeSystemAbility(WINDOW_MANAGER_SERVICE_ID, listener);
    if (ret != ERR_OK) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION,
            "failed to subscribe window manager sa!, ret: %{public}d", ret);
    }
}

void ObjectEditorExtension::SystemAbilityStatusChangeListener::OnAddSystemAbility(int32_t systemAbilityId,
                                                                                  const std::string &deviceId)
{
    OBJECT_EDITOR_LOGD(ObjectEditorDomain::EXTENSION, "systemAbilityId: %{private}d, deviceId: %{private}s",
        systemAbilityId, deviceId.c_str());
    if (systemAbilityId == WINDOW_MANAGER_SERVICE_ID) {
        if (listener_ == nullptr) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "listener is null");
            return;
        }
        Rosen::DisplayManager::GetInstance().RegisterDisplayListener(listener_);
    }
}

void TransformToCWantElement(AbilityBase_Element &element, const AAFwk::Want &want)
{
    element.bundleName = new char[want.GetElement().GetBundleName().length() + 1];
    if (strcpy_s(element.bundleName, want.GetElement().GetBundleName().length() + 1,
                 want.GetElement().GetBundleName().c_str()) != 0) {
        delete[] element.bundleName;
        element.bundleName = nullptr;
        return;
    }
    element.moduleName = new char[want.GetElement().GetModuleName().length() + 1];
    if (strcpy_s(element.moduleName, want.GetElement().GetModuleName().length() + 1,
                 want.GetElement().GetModuleName().c_str()) != 0) {
        delete[] element.bundleName;
        delete[] element.moduleName;
        element.bundleName = nullptr;
        element.moduleName = nullptr;
        return;
    }
    element.abilityName = new char[want.GetElement().GetAbilityName().length() + 1];
    if (strcpy_s(element.abilityName, want.GetElement().GetAbilityName().length() + 1,
                 want.GetElement().GetAbilityName().c_str()) != 0) {
        delete[] element.bundleName;
        delete[] element.moduleName;
        delete[] element.abilityName;
        element.bundleName = nullptr;
        element.moduleName = nullptr;
        element.abilityName = nullptr;
        return;
    }
}

void DestroyCWantElement(AbilityBase_Element &element)
{
    if (element.bundleName != nullptr) {
        delete[] element.bundleName;
        element.bundleName = nullptr;
    }
    if (element.moduleName != nullptr) {
        delete[] element.moduleName;
        element.moduleName = nullptr;
    }
    if (element.abilityName != nullptr) {
        delete[] element.abilityName;
        element.abilityName = nullptr;
    }
}

void ObjectEditorExtension::OnStart(const AAFwk::Want &want)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::EXTENSION, "in");
    if (ceInstance_ != nullptr && ceInstance_->onCreateFunc != nullptr) {
        AbilityBase_Want cWant;
        auto errCode = AAFwk::CWantManager::TransformToCWantWithoutElement(want, false, cWant);
        if (errCode != ABILITY_BASE_ERROR_CODE_NO_ERROR) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION,
                "failed to transform want to c want!, errCode: %{public}d", errCode);
            return;
        }
        AbilityBase_Element element;
        element.moduleName = nullptr;
        element.abilityName = nullptr;
        element.bundleName = nullptr;
        TransformToCWantElement(element, want);
        cWant.element = element;
        ceInstance_->onCreateFunc(ceInstance_.get(), &cWant);
        DestroyCWantElement(element);
    } else {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "ceInstance_ is null or onCreateFunc is null!");
    }
}

void ObjectEditorExtension::OnStop()
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::EXTENSION, "in");
    auto context = GetContext();
    if (!context) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "failed to get context!");
        return;
    }
    // Mark context as stopping — ContextTerminateAbility checks this flag
    // before accessing the weak_ptr, preventing UAF when the underlying
    // ObjectEditorExtensionContext is being torn down.
    ceContext_->isStopping_.store(true, std::memory_order_release);
    /* callback onDestroy */
    bool ret = ConnectionManager::GetInstance().DisconnectCaller(context->GetToken());
    if (ret) {
        OBJECT_EDITOR_LOGI(ObjectEditorDomain::EXTENSION,
                           "the object editor extension connection is not disconnected.");
    }
    if (ceInstance_ != nullptr && ceInstance_->onDestroyFunc != nullptr) {
        OBJECT_EDITOR_LOGI(ObjectEditorDomain::EXTENSION, "call onDestroyFunc");
        ceInstance_->onDestroyFunc(ceInstance_.get());
    }
}

sptr<IRemoteObject> ObjectEditorExtension::OnConnect(const AAFwk::Want &want)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::EXTENSION, "in");
    int32_t clientPid = want.GetParams().GetIntParam("clientPid", 0);
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::EXTENSION, "clientPid:%{public}d", clientPid);
    if (oeContext_ != nullptr) {
        oeContext_->SetClientPid(clientPid);
    } else {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "oeContext_ is nullptr");
    }
    Extension::OnConnect(want);
    // Hand out a dedicated forwarding stub, never `this`:
    // the extension is owned by the runtime's shared_ptr chain, while
    // the IPC stub follows the binder driver's RefBase strong-count
    // lifecycle. Returning this would give the object two independent
    // owners: the binder side deletes it (BR_RELEASE -> RefPtrCallback ->
    // delete this) while the runtime still holds shared_ptr references, and
    // the later final release deletes freed memory (double delete, cppcrash
    // in ~ExtensionImpl). The stub keeps only a weak_ptr, so the extension
    // dying first degrades to EXTENSION_NULL_POINTER instead of a UAF.
    auto remoteObj = sptr<ObjectEditorExtensionConnectStub>::MakeSptr(
        std::static_pointer_cast<ObjectEditorExtension>(shared_from_this()));
    if (remoteObj == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "failed to create connect stub");
        return nullptr;
    }
    return remoteObj;
}

void ObjectEditorExtension::OnDisconnect(const AAFwk::Want &want)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::EXTENSION, "in");
    Extension::OnDisconnect(want);
}

void ObjectEditorExtension::OnCommand(const AAFwk::Want &want, bool restart, int startId)
{
    Extension::OnCommand(want, restart, startId);
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::EXTENSION,
        "start restart: %{public}d, startId: %{private}d", restart, startId);
}

void ObjectEditorExtension::OnCreate(Rosen::DisplayId displayId)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::EXTENSION, "enter");
}

void ObjectEditorExtension::OnDestroy(Rosen::DisplayId displayId)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::EXTENSION, "exit");
}

void ObjectEditorExtension::OnChange(Rosen::DisplayId displayId)
{
    OBJECT_EDITOR_LOGD(ObjectEditorDomain::EXTENSION, "displayId: %{private}" PRIu64 "", displayId);
    auto context = GetContext();
    if (context == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "failed to get context!");
        return;
    }
    auto contextConfig = context->GetConfiguration();
    if (contextConfig == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "failed to get context config!");
        return;
    }
}

std::shared_ptr<struct ContentEmbed_ExtensionContext> ObjectEditorExtension::GetCEContext() const
{
    return ceContext_;
}

ErrCode ObjectEditorExtension::GetSnapshot(const std::string &documentId)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::EXTENSION, "documentId: %{private}s", documentId.c_str());
    if (ceInstance_ == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "ceInstance is null");
        return ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER;
    }
    std::shared_ptr<ContentEmbed_Object> object;
    OH_ContentEmbed_Extension_OnGetCapabilityFunc onGetCapabilityFunc = nullptr;
    OH_ContentEmbed_Extension_OnGetSnapshotFunc onGetSnapshotFunc = nullptr;
    {
        std::lock_guard<std::mutex> lock(ceInstance_->objectsMutex);
        auto iter = ceInstance_->objects.find(documentId);
        if (iter == ceInstance_->objects.end()) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "documentId not found");
            return ObjectorEditorExtensionErrCode::EXTENSION_DOCUMENT_NOT_FOUND;
        }
        if (iter->second == nullptr || iter->second->onGetSnapshotFunc == nullptr) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "onGetSnapshotFunc is nullptr");
            return ObjectorEditorExtensionErrCode::EXTENSION_CALLBACK_NULL;
        }
        uint32_t callingTokenID = IPCSkeleton::GetCallingTokenID();
        if (callingTokenID != iter->second->callerTokenId && IPCSkeleton::GetCallingUid() != OESA_UID) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "invalid caller token id");
            return ObjectorEditorExtensionErrCode::EXTENSION_ERR_INVALID_CALLER_TOKEN;
        }
        object = iter->second;
        // Snapshot under the lock: RegisterOnGetCapabilityFunc and
        // RegisterOnGetSnapshotFunc write these fields under the same mutex. The calls
        // below use the snapshots only, never a re-read of the fields.
        onGetCapabilityFunc = object->onGetCapabilityFunc;
        onGetSnapshotFunc = object->onGetSnapshotFunc;
    }
    // Callbacks invoked outside the lock to prevent deadlock if the callback
    // re-enters and tries to acquire objectsMutex.
    if (onGetCapabilityFunc == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "onGetCapabilityFunc is nullptr");
        return ObjectorEditorExtensionErrCode::EXTENSION_CALLBACK_NULL;
    }
    uint32_t bitmask = 0;
    onGetCapabilityFunc(object.get(), &bitmask);
    if ((bitmask & CE_CAPABILITY_SUPPORT_SNAPSHOT) == 0) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "capability not support");
        return ObjectorEditorExtensionErrCode::EXTENSION_CAPABILITY_NOT_SUPPORT;
    }
    onGetSnapshotFunc(object.get());
    return ObjectorEditorExtensionErrCode::EXTENSION_OK;
}

ErrCode ObjectEditorExtension::DoEdit(const std::string &documentId)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::EXTENSION, "documentId: %{private}s", documentId.c_str());
    if (ceInstance_ == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "ceInstance is null");
        return ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER;
    }
    std::shared_ptr<ContentEmbed_Object> object;
    OH_ContentEmbed_Extension_OnGetCapabilityFunc onGetCapabilityFunc = nullptr;
    OH_ContentEmbed_Extension_OnDoEditFunc onDoEditFunc = nullptr;
    {
        std::lock_guard<std::mutex> lock(ceInstance_->objectsMutex);
        auto iter = ceInstance_->objects.find(documentId);
        if (iter == ceInstance_->objects.end()) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "documentId not found");
            return ObjectorEditorExtensionErrCode::EXTENSION_DOCUMENT_NOT_FOUND;
        }
        if (iter->second == nullptr || iter->second->onDoEditFunc == nullptr) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "onDoEditFunc is nullptr");
            return ObjectorEditorExtensionErrCode::EXTENSION_CALLBACK_NULL;
        }
        uint32_t callingTokenID = IPCSkeleton::GetCallingTokenID();
        if (callingTokenID != iter->second->callerTokenId && IPCSkeleton::GetCallingUid() != OESA_UID) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "invalid caller token id");
            return ObjectorEditorExtensionErrCode::EXTENSION_ERR_INVALID_CALLER_TOKEN;
        }
        object = iter->second;
        // Snapshot under the lock: RegisterOnGetCapabilityFunc and
        // RegisterOnDoEditFunc write these fields under the same mutex.
        // The calls below use the snapshots only, never a re-read of the fields.
        onGetCapabilityFunc = object->onGetCapabilityFunc;
        onDoEditFunc = object->onDoEditFunc;
    }
    // Callbacks invoked outside the lock to prevent deadlock if the callback
    // re-enters and tries to acquire objectsMutex.
    if (onGetCapabilityFunc == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "onGetCapabilityFunc is nullptr");
        return ObjectorEditorExtensionErrCode::EXTENSION_CALLBACK_NULL;
    }
    uint32_t bitmask = 0;
    onGetCapabilityFunc(object.get(), &bitmask);
    if ((bitmask & CE_CAPABILITY_SUPPORT_DO_EDIT) == 0) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "capability not support");
        return ObjectorEditorExtensionErrCode::EXTENSION_CAPABILITY_NOT_SUPPORT;
    }
    onDoEditFunc(object.get());
    return ObjectorEditorExtensionErrCode::EXTENSION_OK;
}

ErrCode ObjectEditorExtension::GetEditStatus(const std::string &documentId, bool *isEditing, bool *isModified)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::EXTENSION, "documentId: %{private}s", documentId.c_str());
    if (ceInstance_ == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "ceInstance is null");
        return ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER;
    }
    if (isEditing == nullptr || isModified == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "isEditing or isModified is null");
        return ObjectorEditorExtensionErrCode::EXTENSION_PARAM_INVALID;
    }
    std::shared_ptr<ContentEmbed_Object> object;
    OH_ContentEmbed_Extension_OnGetEditStatusFunc onGetEditStatusFunc = nullptr;
    {
        std::lock_guard<std::mutex> lock(ceInstance_->objectsMutex);
        auto iter = ceInstance_->objects.find(documentId);
        if (iter == ceInstance_->objects.end()) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "documentId not found");
            return ObjectorEditorExtensionErrCode::EXTENSION_DOCUMENT_NOT_FOUND;
        }
        if (iter->second == nullptr || iter->second->onGetEditStatusFunc == nullptr) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "onGetEditStatusFunc is nullptr");
            return ObjectorEditorExtensionErrCode::EXTENSION_CALLBACK_NULL;
        }
        uint32_t callingTokenID = IPCSkeleton::GetCallingTokenID();
        if (callingTokenID != iter->second->callerTokenId && IPCSkeleton::GetCallingUid() != OESA_UID) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "invalid caller token id");
            return ObjectorEditorExtensionErrCode::EXTENSION_ERR_INVALID_CALLER_TOKEN;
        }
        object = iter->second;
        // Snapshot under the lock: RegisterOnGetEditStatusFunc writes this
        // field under the same mutex. The call below
        // uses the snapshot only, never a re-read of the field.
        onGetEditStatusFunc = object->onGetEditStatusFunc;
    }
    // Callback invoked outside the lock to prevent deadlock if the callback
    // re-enters and tries to acquire objectsMutex.
    onGetEditStatusFunc(object.get(), isEditing, isModified);
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::EXTENSION, "isEditing:%{public}d, isModified:%{public}d",
        *isEditing, *isModified);
    return ObjectorEditorExtensionErrCode::EXTENSION_OK;
}

ErrCode ObjectEditorExtension::GetExtensionEditStatus(bool &isEditing)
{
    isEditing = false;
    int callingUid = IPCSkeleton::GetCallingUid();
    if (callingUid != OESA_UID) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "invalid calling uid: %{private}d, expected: %{private}d",
            callingUid, OESA_UID);
        return ObjectorEditorExtensionErrCode::EXTENSION_ERR_INVALID_UID;
    }
    if (ceInstance_ == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "ceInstance is null");
        return ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER;
    }
    // Copy all valid shared_ptrs under the lock so callbacks can be invoked
    // outside without risking deadlock if they re-enter and acquire objectsMutex.
    // The function pointers are snapshotted under the same lock:
    // RegisterOnGetEditStatusFunc writes them under that mutex,
    // and the calls below use the snapshots only.
    std::vector<std::pair<std::shared_ptr<ContentEmbed_Object>,
        OH_ContentEmbed_Extension_OnGetEditStatusFunc>> objectsSnapshot;
    {
        std::lock_guard<std::mutex> lock(ceInstance_->objectsMutex);
        for (const auto &iter : ceInstance_->objects) {
            if (iter.second == nullptr || iter.second->onGetEditStatusFunc == nullptr) {
                OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "onGetEditStatusFunc is nullptr");
                continue;
            }
            objectsSnapshot.emplace_back(iter.second, iter.second->onGetEditStatusFunc);
        }
    }
    for (const auto &object : objectsSnapshot) {
        bool objectIsEditing = false;
        bool objectIsModified = false;
        object.second(object.first.get(), &objectIsEditing, &objectIsModified);
        if (objectIsEditing) {
            isEditing = true;
            break;
        }
    }
    return ObjectorEditorExtensionErrCode::EXTENSION_OK;
}

ErrCode ObjectEditorExtension::GetCapability(const std::string &documentId, uint32_t *bitmask)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::EXTENSION, "in");
    if (ceInstance_ == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "ceInstance is null");
        return ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER;
    }
    if (bitmask == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "bitmask is null");
        return ObjectorEditorExtensionErrCode::EXTENSION_PARAM_INVALID;
    }
    std::shared_ptr<ContentEmbed_Object> object;
    OH_ContentEmbed_Extension_OnGetCapabilityFunc onGetCapabilityFunc = nullptr;
    {
        std::lock_guard<std::mutex> lock(ceInstance_->objectsMutex);
        auto iter = ceInstance_->objects.find(documentId);
        if (iter == ceInstance_->objects.end()) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "documentId not found");
            return ObjectorEditorExtensionErrCode::EXTENSION_DOCUMENT_NOT_FOUND;
        }
        if (iter->second == nullptr || iter->second->onGetCapabilityFunc == nullptr) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "onGetCapabilityFunc is nullptr");
            return ObjectorEditorExtensionErrCode::EXTENSION_CALLBACK_NULL;
        }
        uint32_t callingTokenID = IPCSkeleton::GetCallingTokenID();
        if (callingTokenID != iter->second->callerTokenId && IPCSkeleton::GetCallingUid() != OESA_UID) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "invalid caller token id");
            return ObjectorEditorExtensionErrCode::EXTENSION_ERR_INVALID_CALLER_TOKEN;
        }
        object = iter->second;
        // Snapshot under the lock: RegisterOnGetCapabilityFunc writes this
        // field under the same mutex. The call below
        // uses the snapshot only, never a re-read of the field.
        onGetCapabilityFunc = object->onGetCapabilityFunc;
    }
    // Callback invoked outside the lock to prevent deadlock if the callback
    // re-enters and tries to acquire objectsMutex.
    onGetCapabilityFunc(object.get(), bitmask);
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::EXTENSION, "bitmask: %{public}u", *bitmask);
    return ObjectorEditorExtensionErrCode::EXTENSION_OK;
}

ErrCode ObjectEditorExtension::Close(const std::string &documentId, bool &isAllObjectsRemoved,
    uint32_t callerTokenId)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::EXTENSION, "documentId: %{private}s", documentId.c_str());
    int callingUid = IPCSkeleton::GetCallingUid();
    if (callingUid != OESA_UID) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "invalid calling uid: %{private}d, expected: %{private}d",
            callingUid, OESA_UID);
        return ObjectorEditorExtensionErrCode::EXTENSION_ERR_INVALID_UID;
    }
    if (ceInstance_ == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "ceInstance is null");
        return ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER;
    }
    std::shared_ptr<ContentEmbed_Object> object;
    OH_ContentEmbed_Extension_OnObjectDetachFunc onDetachFunc = nullptr;
    {
        std::lock_guard<std::mutex> lock(ceInstance_->objectsMutex);
        isAllObjectsRemoved = ceInstance_->objects.size() == 0;
        auto iter = ceInstance_->objects.find(documentId);
        if (iter == ceInstance_->objects.end()) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "documentId not found");
            return ObjectorEditorExtensionErrCode::EXTENSION_DOCUMENT_NOT_FOUND;
        }
        if (iter->second == nullptr) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "object is nullptr");
            return ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER;
        }
        if (callerTokenId != iter->second->callerTokenId) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "invalid caller token id");
            return ObjectorEditorExtensionErrCode::EXTENSION_ERR_INVALID_CALLER_TOKEN;
        }
        object = iter->second;
        ceInstance_->objects.erase(iter);
        isAllObjectsRemoved = ceInstance_->objects.size() == 0;
        onDetachFunc = ceInstance_->onObjectDetachFunc;
    }
    // Callback invoked outside the lock to prevent deadlock if the callback
    // re-enters and tries to acquire objectsMutex.
    // The object is kept alive by the local shared_ptr even though it has
    // been removed from the map.
    ErrCode ret = ObjectorEditorExtensionErrCode::EXTENSION_CALLBACK_NULL;
    if (onDetachFunc != nullptr) {
        OBJECT_EDITOR_LOGI(ObjectEditorDomain::EXTENSION, "call onObjectDetachFunc");
        onDetachFunc(ceInstance_.get(), object.get());
        ret = ObjectorEditorExtensionErrCode::EXTENSION_OK;
    }
    return ret;
}

bool CheckFilePermission(std::string filename)
{
    if (filename.empty()) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "filename is empty");
        return false;
    }
    return access(filename.c_str(), R_OK | W_OK) == 0;
}

bool CheckFileValid(const std::unique_ptr<ObjectEditorDocument> &document)
{
    if ((!document->GetTmpFileUri().has_value() && !document->GetLinking()) ||
        document->GetSnapshotUri().empty()) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "tmpFileUri or snapshotUri is empty");
        return false;
    }
    if (!document->GetLinking() && !CheckFilePermission(document->GetTmpFilePath())) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "tmpFilePath permission denied");
        return false;
    }
    if (!CheckFilePermission(document->GetSnapshotPath())) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "snapshotPath permission denied");
        return false;
    }
    // When inserting as existing file, need to validate nativeFileUri
    if (document->GetOperateType() == OperateType::CREATE_BY_FILE) {
        if (!CheckFilePermission(document->GetNativeFilePath())) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "nativeFilePath permission denied");
            return false;
        }
        // If it's also a linking scenario, need to additionally validate the original file
        if (document->GetLinking() && !CheckFilePermission(document->GetOriFilePath())) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "oriFilePath permission denied");
            return false;
        }
    }
    return true;
}

ErrCode ObjectEditorExtension::CreateObject(std::unique_ptr<ObjectEditorDocument> document,
    const sptr<IObjectEditorClientCallback> &clientCb, uint32_t callerTokenId)
{
    if (document == nullptr || ceInstance_ == nullptr) {
        return ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER;
    }
    std::string documentId = document->GetDocumentId();
    // Build the object fully before touching the shared map. Filling the
    // fields only mutates this local shared_ptr, so no lock is needed, and
    // building first allows the existence check and the insert below to
    // share one critical section. The previous two-phase check left a
    // lock-free gap between its two checks in which a concurrent
    // Close(documentId) could erase the entry and fire onDetach; the second
    // check then passed, this call re-inserted and fired onAttach after
    // that onDetach, breaking the "close means gone" ordering.
    auto object = std::make_shared<struct ContentEmbed_Object>();
    if (object == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "create object failed");
        return ObjectorEditorExtensionErrCode::EXTENSION_MEMORY_ALLOCATION_FAILED;
    }
    object->document = std::make_unique<struct ContentEmbed_Document>();
    if (object->document == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "create document failed");
        return ObjectorEditorExtensionErrCode::EXTENSION_MEMORY_ALLOCATION_FAILED;
    }
    object->ceInstance = ceInstance_;
    object->document->oeid = document->GetOEid();
    object->document->linking = document->GetLinking();
    object->document->oeDocumentInner = std::move(document);
    object->clientCb = clientCb;
    object->callerTokenId = callerTokenId;
    OH_ContentEmbed_Extension_OnObjectAttachFunc onAttachFunc = nullptr;
    {
        std::lock_guard<std::mutex> lock(ceInstance_->objectsMutex);
        auto iter = ceInstance_->objects.find(documentId);
        if (iter != ceInstance_->objects.end()) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "documentId already initial");
            return ObjectorEditorExtensionErrCode::EXTENSION_DOCUMENT_ALREADY_INITIAL;
        }
        ceInstance_->objects.insert({documentId, object});
        onAttachFunc = ceInstance_->onObjectAttachFunc;
    }
    // Callbacks invoked outside the lock to prevent deadlock if the callback
    // re-enters and tries to acquire objectsMutex
    if (onAttachFunc != nullptr) {
        onAttachFunc(ceInstance_.get(), object.get());
    }
    if (object->document->oeDocumentInner->GetOperateType() == OperateType::CREATE_BY_FILE) {
        OBJECT_EDITOR_LOGI(ObjectEditorDomain::EXTENSION, "create document by file");
        if (object->document->linking) {
            OBJECT_EDITOR_LOGI(ObjectEditorDomain::EXTENSION, "create document by file linking");
            return ObjectorEditorExtensionErrCode::EXTENSION_OK;
        }
        // Snapshot under the lock: RegisterOnWriteToDataStreamFunc writes
        // this field under the same mutex. The check
        // and the call below use the snapshot only, never a re-read of the
        // field.
        OH_ContentEmbed_Extension_OnWriteToDataStreamFunc onWriteToDataStreamFunc = nullptr;
        {
            std::lock_guard<std::mutex> lock(ceInstance_->objectsMutex);
            onWriteToDataStreamFunc = object->onWriteToDataStreamFunc;
        }
        if (onWriteToDataStreamFunc == nullptr) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "onWriteToDataStreamFunc is nullptr");
            // Roll back only when the map still holds the object this call
            // inserted: a concurrent Close may have erased it already, and a
            // newer CreateObject may have re-inserted a different object
            // under the same documentId, which must not be erased here.
            std::lock_guard<std::mutex> lock(ceInstance_->objectsMutex);
            auto iter = ceInstance_->objects.find(documentId);
            if (iter != ceInstance_->objects.end() && iter->second == object) {
                ceInstance_->objects.erase(iter);
            }
            return ObjectorEditorExtensionErrCode::EXTENSION_CALLBACK_NULL;
        }
        onWriteToDataStreamFunc(object.get());
    }
    return ObjectorEditorExtensionErrCode::EXTENSION_OK;
}

ErrCode ObjectEditorExtension::Initial(std::unique_ptr<ObjectEditorDocument> document,
    const sptr<IObjectEditorClientCallback> &clientCb, uint32_t callerTokenId)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::EXTENSION, "extension");
    if (!moduleLoaded_.load()) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "module load failed");
        return ObjectorEditorExtensionErrCode::EXTENSION_MODULE_LOAD_FAILED;
    }
    if (document == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "document is nullptr");
        return ObjectorEditorExtensionErrCode::EXTENSION_PARAM_INVALID;
    }
    if (clientCb == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "clientCb is nullptr");
        return ObjectorEditorExtensionErrCode::EXTENSION_PARAM_INVALID;
    }
    if (!CheckFileValid(document)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "extension file invalid");
        return ObjectorEditorExtensionErrCode::EXTENSION_PARAM_INVALID;
    }
    if (ceInstance_ == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "ceInstance is nullptr");
        return ObjectorEditorExtensionErrCode::EXTENSION_NULL_POINTER;
    }
    if (ceInstance_->onObjectAttachFunc == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "onObjectAttachFunc is nullptr");
        return ObjectorEditorExtensionErrCode::EXTENSION_CALLBACK_NULL;
    }
    int callingUid = IPCSkeleton::GetCallingUid();
    if (callingUid != OESA_UID) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::EXTENSION, "invalid calling uid: %{private}d, expected: %{private}d",
            callingUid, OESA_UID);
        return ObjectorEditorExtensionErrCode::EXTENSION_ERR_INVALID_UID;
    }
    document->RestoreStorage();
    document->FlushOEid();
    return CreateObject(std::move(document), clientCb, callerTokenId);
}

int32_t ObjectEditorExtension::CallbackEnter([[maybe_unused]] uint32_t code)
{
    OBJECT_EDITOR_LOGD(ObjectEditorDomain::EXTENSION, "extension code: %{public}u", code);
    return ObjectorEditorExtensionErrCode::EXTENSION_OK;
}

int32_t ObjectEditorExtension::CallbackExit([[maybe_unused]] uint32_t code, [[maybe_unused]] int32_t result)
{
    OBJECT_EDITOR_LOGD(ObjectEditorDomain::EXTENSION, "extension code: %{public}u", code);
    return result;
}

ObjectEditorExtension::~ObjectEditorExtension()
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::EXTENSION, "destructor");
}
// LCOV_EXCL_STOP
} // namespace AbilityRuntime
} // namespace OHOS