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

#include <fstream>
#include <iostream>
#include <vector>
#include <cerrno>
#include <chrono>

#include "accesstoken_kit.h"
#include "ipc_skeleton.h"

#include "system_ability_definition.h"
#include "uri_permission_manager_client.h"
#include "want.h"
#include "common_func.h"
#include "utd_client.h"

#include "ability_info.h"
#include "app_mgr_client.h"
#include "running_process_info.h"

#include "appexecfwk_errors.h"
#include "iservice_registry.h"
#include "common_event_manager.h"
#include "common_event_support.h"
#include "res_config.h"

#include "hilog_object_editor.h"
#include "object_editor_config.h"
#include "object_editor_err_code.h"
#include "object_editor_extension_proxy.h"
#include "object_editor_manager_database.h"
#include "object_editor_manager_system_ability.h"
#include "object_editor_manager_utils.h"
#include "object_editor_permission_utils.h"
#include "object_editor_bms_utils.h"
#include "system_utils.h"
#include "user_mgr.h"
#include "hisysevent.h"
#include "object_editor_common.h"
using namespace OHOS::AAFwk;

namespace OHOS {
namespace ObjectEditor {
// LCOV_EXCL_START
namespace {
constexpr const char* DIVERSION_MAP_JSON_PATH = "/system/etc/office_service/object_editor_service/diversion_map.json";
constexpr int32_t MAX_CONNECTION_COUNT = 2;
constexpr int32_t MAX_REQUEST_COUNT = 50;
constexpr int32_t WINDOW_SIZE_MS = 1000;
constexpr int32_t APP_INDEX_MAIN = 0;
constexpr int ILLEGAL_REQUEST_CODE = -1;
// System-only Want params clears only for non-system callers; this SA IS a
// system caller, so it must strip them itself before forwarding a caller Want.
constexpr const char* WINDOW_PARAM_SUGGESTION_SOURCE = "ohos.multiwindow.suggestionSource";
constexpr const char* WINDOW_PARAM_APP_LABEL = "ohos.multiwindow.appLabel";
constexpr const char* WINDOW_PARAM_SOURCE_BUNDLE_NAME = "ohos.multiwindow.sourceBundleName";
constexpr const char* WINDOW_PARAM_SOURCE_ABILITY_NAME = "ohos.multiwindow.sourceAbilityName";
// SA-internal launch-mode control key: the target ability must never observe it.
constexpr const char* CONTENT_EMBED_SAME_PROCESS_FLAG = "ohos.contentEmbed.isRunningInContentEmbedProcess";
}

IMPLEMENT_SINGLE_INSTANCE(ObjectEditorManagerSystemAbility);
const bool REGISTER_RESULT =
    SystemAbility::MakeAndRegisterAbility(&ObjectEditorManagerSystemAbility::GetInstance());
std::atomic<bool> ObjectEditorManagerSystemAbility::timerRunning_{false};
std::atomic<bool> ObjectEditorManagerSystemAbility::timerNotify_{false};
std::mutex ObjectEditorManagerSystemAbility::mutexTimer_;
std::condition_variable ObjectEditorManagerSystemAbility::cvTimer_;
std::mutex ObjectEditorManagerSystemAbility::connectionMapMutex_;
std::map<sptr<IRemoteObject>, sptr<ObjectEditorConnection>> ObjectEditorManagerSystemAbility::connectionMap_;
std::mutex ObjectEditorManagerSystemAbility::connectMutex_;
std::string ObjectEditorManagerSystemAbility::permissionClient_("ohos.permission.CONNECT_OBJECTEDITOR_EXTENSION");
std::mutex ObjectEditorManagerSystemAbility::extensionStopReasonMapMutex_;
std::map<sptr<IRemoteObject>, std::shared_ptr<ExtensionStop>> ObjectEditorManagerSystemAbility::extensionStopReasonMap_;
std::mutex ObjectEditorManagerSystemAbility::extensionStopCleanMutex_;
std::condition_variable ObjectEditorManagerSystemAbility::cvExtensionStopClean_;

std::atomic<bool> ObjectEditorManagerSystemAbility::extensionStopCleanNotify_{false};
std::atomic<bool> ObjectEditorManagerSystemAbility::extensionStopCleanExit_{false};
std::atomic<bool> ObjectEditorManagerSystemAbility::extensionStopCleanRunning_{false};

void ObjectEditorManagerSystemAbility::RegisterExtensionStopReason(const sptr<IRemoteObject> &remoteObject,
    ExtensionStopReason reason)
{
    if (remoteObject == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "remoteObject is null");
        return;
    }
    std::unique_lock<std::mutex> lock(extensionStopReasonMapMutex_);
    auto extensionStop = std::make_shared<ExtensionStop>();
    extensionStop->reason = reason;
    extensionStop->timestamp = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
    extensionStopReasonMap_[remoteObject] = extensionStop;
    
    extensionStopCleanNotify_.store(true);
    cvExtensionStopClean_.notify_one();
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "register extension stop reason: %{public}d", static_cast<int>(reason));
}

ErrCode ObjectEditorManagerSystemAbility::QueryExtensionStopReason(const sptr<IRemoteObject> &oeExtensionRemoteObject,
    ExtensionStopReason &stopReason)
{
    if (oeExtensionRemoteObject == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "oeExtensionRemoteObject is null");
        return ObjectEditorManagerErrCode::SA_INVALID_PARAMETER;
    }
    std::unique_lock<std::mutex> lock(extensionStopReasonMapMutex_);
    auto it = extensionStopReasonMap_.find(oeExtensionRemoteObject);
    if (it == extensionStopReasonMap_.end()) {
        OBJECT_EDITOR_LOGW(ObjectEditorDomain::SA, "extension stop reason not found");
        stopReason = ExtensionStopReason::UNKNOWN;
        return ObjectEditorManagerErrCode::SA_OK;
    }
    stopReason = it->second->reason;
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "query extension stop reason: %{public}d", static_cast<int>(stopReason));
    return ObjectEditorManagerErrCode::SA_OK;
}

void ObjectEditorManagerSystemAbility::TimerThreadCleanExtensionStopReason()
{
    constexpr int32_t CLEAN_INTERVAL_S = 60;
    constexpr uint64_t CLEAN_THRESHOLD_MS = 60000;
    while (!extensionStopCleanExit_.load()) {
        std::unique_lock<std::mutex> lock(extensionStopCleanMutex_);
        auto waitResult = cvExtensionStopClean_.wait_for(lock, std::chrono::seconds(CLEAN_INTERVAL_S),
            []() { return extensionStopCleanNotify_.load() || extensionStopCleanExit_.load(); });
        if (extensionStopCleanExit_.load()) {
            break;
        }
        if (waitResult) {
            extensionStopCleanNotify_.store(false);
            continue;
        }
        uint64_t nowMs = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count());
        std::unique_lock<std::mutex> lockMap(extensionStopReasonMapMutex_);
        for (auto it = extensionStopReasonMap_.begin(); it != extensionStopReasonMap_.end();) {
            if (nowMs - it->second->timestamp >= CLEAN_THRESHOLD_MS) {
                OBJECT_EDITOR_LOGD(ObjectEditorDomain::SA, "clean extension stop reason for remoteObject");
                it = extensionStopReasonMap_.erase(it);
            } else {
                ++it;
            }
        }
    }
}

ObjectEditorManagerSystemAbility::ObjectEditorManagerSystemAbility()
    : SystemAbility(OBJECT_EDITOR_SERVICE_SA_ID, true)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "constructor");
    ReadDiversionsJsonFile();
    ObjectEditorManagerDatabase::GetInstance().Init();
    InitScreenChangedCommonEventSubscriber();
}

ObjectEditorManagerSystemAbility::~ObjectEditorManagerSystemAbility()
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "deconstructor");
    extensionStopCleanExit_.store(true);
    extensionStopCleanNotify_.store(true);
    cvExtensionStopClean_.notify_one();
    if (cleanThread_.joinable()) {
        cleanThread_.join();
    }
    extensionStopCleanRunning_.store(false);
}

void ObjectEditorManagerSystemAbility::InitScreenChangedCommonEventSubscriber()
{
    EventFwk::MatchingSkills matchingSkills;
    matchingSkills.AddEvent(EventFwk::CommonEventSupport::COMMON_EVENT_SCREEN_LOCKED);
    matchingSkills.AddEvent(EventFwk::CommonEventSupport::COMMON_EVENT_SCREEN_UNLOCKED);
    EventFwk::CommonEventSubscribeInfo subscribeInfo(matchingSkills);
    screenChangedReceiver_ = std::make_shared<ObjectEditorScreenChangeReceiver>(subscribeInfo);
    auto ret = OHOS::EventFwk::CommonEventManager::SubscribeCommonEvent(screenChangedReceiver_);
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "subscribe common event ret:%{public}d", ret);
    if (!ret) {
        screenChangedReceiver_ = nullptr;
    }
}

void ObjectEditorManagerSystemAbility::ResetScreenChangedCommonEventSubscriber()
{
    if (screenChangedReceiver_ == nullptr) {
        OBJECT_EDITOR_LOGW(ObjectEditorDomain::SA, "screenChangedReceiver_ is null");
        return;
    }
    auto ret = OHOS::EventFwk::CommonEventManager::UnSubscribeCommonEvent(screenChangedReceiver_);
    if (ret != ERR_OK) {
        OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "unsubscribe common event ret:%{public}d", ret);
    }
    screenChangedReceiver_ = nullptr;
}

void ObjectEditorManagerSystemAbility::OnStart()
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "in");
    if (state_ == ServiceRunningState::STATE_RUNNING) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "already running");
        return;
    }
    fdsan_set_error_level(FDSAN_ERROR_LEVEL_FATAL);
    bool expected = false;
    if (extensionStopCleanRunning_.compare_exchange_strong(expected, true)) {
        extensionStopCleanExit_.store(false);
        cleanThread_ = std::thread([]() { TimerThreadCleanExtensionStopReason(); });
    }
    bool res = Publish(this);
    if (!res) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "Publish failed");
    } else {
        state_ = ServiceRunningState::STATE_RUNNING;
        OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "Publish success");
    }
}

void ObjectEditorManagerSystemAbility::OnStop()
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "in");
    ResetScreenChangedCommonEventSubscriber();
    extensionStopCleanExit_.store(true);
    extensionStopCleanNotify_.store(true);
    cvExtensionStopClean_.notify_one();
    if (cleanThread_.joinable()) {
        cleanThread_.join();
    }
    extensionStopCleanRunning_.store(false);
    if (state_ != ServiceRunningState::STATE_RUNNING) {
        OBJECT_EDITOR_LOGW(ObjectEditorDomain::SA, "not running");
        return;
    }
    state_ = ServiceRunningState::STATE_NOT_START;
}

int32_t ObjectEditorManagerSystemAbility::OnIdle(const SystemAbilityOnDemandReason &idleReason)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "in");
    return 0;
}

void ObjectEditorManagerSystemAbility::ParseDiversionItem(cJSON *diversionItem)
{
    cJSON *sourceOEid = cJSON_GetObjectItemCaseSensitive(diversionItem, "sourceOEid");
    cJSON *targetOEid = cJSON_GetObjectItemCaseSensitive(diversionItem, "targetOEid");
    cJSON *minVersion = cJSON_GetObjectItemCaseSensitive(diversionItem, "minVersion");
    if (!cJSON_IsString(sourceOEid) || !cJSON_IsString(targetOEid) || !cJSON_IsString(minVersion)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "get field failed");
        return;
    }
    if (sourceOEid->valuestring == nullptr || strlen(sourceOEid->valuestring) == 0) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "sourceOEid is null or empty");
        return;
    }
    if (targetOEid->valuestring == nullptr || strlen(targetOEid->valuestring) == 0) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "targetOEid is null or empty");
        return;
    }
    if (minVersion->valuestring == nullptr || strlen(minVersion->valuestring) == 0) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "minVersion is null or empty");
        return;
    }
    ContentEmbed_Diversion diversion;
    diversion.sourceOEid = sourceOEid->valuestring;
    diversion.targetOEid = targetOEid->valuestring;
    diversion.minVersion = minVersion->valuestring;
    std::unique_lock lock(diversionMapMutex_);
    diversionMap_[diversion.sourceOEid] = diversion;
}

void ObjectEditorManagerSystemAbility::ReadDiversionsJsonFile()
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "in");
    std::ifstream inFile(DIVERSION_MAP_JSON_PATH);
    if (!inFile.is_open()) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "open file failed");
        return;
    }
    std::string content((std::istreambuf_iterator<char>(inFile)),
        std::istreambuf_iterator<char>());
    inFile.close();
    if (content.empty()) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "file content is empty");
        return;
    }
    cJSON *json = cJSON_Parse(content.c_str());
    if (json == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "parse json failed");
        return;
    }
    auto cJSONDelete = [](cJSON *p) {
        if (p == nullptr) {
            return;
        }
        cJSON_Delete(p);
    };
    std::unique_ptr<cJSON, decltype(cJSONDelete)> jsonGuard(json, cJSONDelete);

    cJSON *diversionsArray = cJSON_GetObjectItemCaseSensitive(json, "diversions");
    if (diversionsArray == nullptr || !cJSON_IsArray(diversionsArray)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "get diversions array failed");
        return;
    }
    int32_t diversionsArraySize = cJSON_GetArraySize(diversionsArray);
    for (int32_t i = 0; i < diversionsArraySize; i++) {
        cJSON *diversionItem = cJSON_GetArrayItem(diversionsArray, i);
        if (diversionItem == nullptr) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "get diversion item failed");
            continue;
        }
        ParseDiversionItem(diversionItem);
    }
}

void ObjectEditorManagerSystemAbility::TimerThreadStopSA()
{
    while (true) {
        std::unique_lock<std::mutex> lock(mutexTimer_);
        auto waitResult = cvTimer_.wait_for(lock, std::chrono::seconds(SA_EXIT_TIME_S),
            [this]() { return timerNotify_.load(); });
        bool shouldUnload = false;
        {
            std::unique_lock<std::mutex> lockExtension(connectionMapMutex_);
            shouldUnload = !waitResult && connectionMap_.empty();
        }
        if (shouldUnload) {
            // Release the cv mutex before the samgr binder call: holding it
            // across UnloadSystemAbility would block ResetStopSATimer's
            // predicate store (and, through mutexCallback_, pile up every
            // IPC command entering CallbackEnter) for the whole call.
            lock.unlock();
            auto sam = SystemAbilityManagerClient::GetInstance().GetSystemAbilityManager();
            if (sam == nullptr) {
                OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "get system ability manager failed");
                break;
            }
            int32_t result = sam->UnloadSystemAbility(OBJECT_EDITOR_SERVICE_SA_ID);
            OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "UnloadSystemAbility result:%{public}d", result);
            break;
        }
        timerNotify_.store(false);
    }
    timerRunning_.store(false);
}

int32_t ObjectEditorManagerSystemAbility::CallbackEnter([[maybe_unused]] uint32_t code)
{
    if (!CheckCallingPermission(code)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "permission:%{public}s denied", permissionClient_.c_str());
        return ObjectEditorManagerErrCode::SA_PERMISSION_DENIED;
    }
    ResetStopSATimer();
    if (!CheckRateLimitAdvanced()) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "rate limit advanced");
        return ObjectEditorManagerErrCode::SA_CONNECT_LIMIT_EXCEED;
    }
    return ERR_NONE;
}

bool ObjectEditorManagerSystemAbility::CheckRateLimitAdvanced()
{
    auto now = std::chrono::steady_clock::now();
    auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
    uint64_t windowStartMs = windowStartMs_.load();
    if (static_cast<uint64_t>(nowMs) - windowStartMs >= static_cast<uint64_t>(WINDOW_SIZE_MS)) {
        if (windowStartMs_.compare_exchange_strong(windowStartMs, nowMs)) {
            requestCount_.store(1);
            return true;
        }
    }
    uint32_t requestCount = requestCount_.fetch_add(1);
    return requestCount < MAX_REQUEST_COUNT;
}

bool ObjectEditorManagerSystemAbility::CheckCallingPermission(uint32_t code)
{
    if (code <= static_cast<uint32_t>(IObjectEditorManagerIpcCode::IPC_CODE_START) ||
        code >= static_cast<uint32_t>(IObjectEditorManagerIpcCode::IPC_CODE_END)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "code %{public}u out of range", code);
        return false;
    }
    switch (static_cast<IObjectEditorManagerIpcCode>(code)) {
        case IObjectEditorManagerIpcCode::COMMAND_START_OBJECT_EDITOR_EXTENSION:
        case IObjectEditorManagerIpcCode::COMMAND_GET_OEID_BY_FILE_EXTENSION:
        case IObjectEditorManagerIpcCode::COMMAND_GET_ICON_BY_OEID:
        case IObjectEditorManagerIpcCode::COMMAND_GET_FORMAT_NAME:
        case IObjectEditorManagerIpcCode::COMMAND_GET_FORMAT_BY_OEID_AND_LOCALE:
        case IObjectEditorManagerIpcCode::COMMAND_GET_FORMATS_BY_LOCALE:
        case IObjectEditorManagerIpcCode::COMMAND_STOP_OBJECT_EDITOR_EXTENSION:
        case IObjectEditorManagerIpcCode::COMMAND_QUERY_EXTENSION_STOP_REASON: {
            return ObjectEditorPermissionUtils::CheckCallingPermission(permissionClient_);
        }
        case IObjectEditorManagerIpcCode::COMMAND_START_UI_ABILITY: {
            return ObjectEditorPermissionUtils::CheckCallingPermission(PERMISSION_SERVER);
        }
        default: {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "unknown code:%{public}d", code);
            return false;
        }
    }
}

void ObjectEditorManagerSystemAbility::ResetStopSATimer()
{
    std::unique_lock<std::mutex> lock(mutexCallback_);
    bool expected = false;
    if (timerRunning_.compare_exchange_strong(expected, true)) {
        std::thread([this]() { TimerThreadStopSA(); }).detach();
    } else {
        // Pair the predicate store with cvTimer_'s own mutex: without it
        // the store can land between the timer thread's predicate check
        // and its blocking, the lost notify leaves the 600s countdown
        // un-restarted, and the SA unloads right after fresh.
        // mutexCallback_ -> mutexTimer_ is one-way: mutexCallback_'s only
        // taker is this function.
        std::unique_lock<std::mutex> lockTimer(mutexTimer_);
        timerNotify_.store(true);
        cvTimer_.notify_one();
    }
}

int32_t ObjectEditorManagerSystemAbility::CallbackExit([[maybe_unused]] uint32_t code,
    [[maybe_unused]] int32_t result)
{
    return result;
}

ObjectEditorManagerErrCode ObjectEditorManagerSystemAbility::GetObjectEditorFormat(
    const ObjectEditorDocument &document,
    std::unique_ptr<ObjectEditorFormat> &objectEditorFormat,
    bool &isPackageExtension)
{
    if (document.GetOEid() == PACKAGE_OEID) {
        OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "oeid is package");
        if (document.GetOperateType() == OperateType::CREATE_BY_OEID) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "package oeid create by oeid with empty oriFileUri");
            return ObjectEditorManagerErrCode::SA_INVALID_PARAMETER;
        }
        if (document.GetOperateType() == OperateType::EDIT) {
            isPackageExtension = true;
            return ObjectEditorManagerErrCode::SA_OK;
        }
    }
    auto errCode = ObjectEditorManagerErrCode::SA_DB_QUERY_EMPTY;
    if (document.GetOperateType() == OperateType::CREATE_BY_FILE && document.GetOriFileUri().has_value()) {
        std::vector<std::unique_ptr<ObjectEditorFormat>> objectEditorFormats;
        std::string fileExt = SystemUtils::GetFileSuffix(document.GetOriFileUri().value());
        if (!fileExt.empty()) {
            errCode = ObjectEditorManagerDatabase::GetInstance().GetObjectEditorFormatsByFileExt(
                fileExt, objectEditorFormats);
        }
        if (errCode == ObjectEditorManagerErrCode::SA_DB_QUERY_EMPTY) {
            OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "use package extension");
            isPackageExtension = true;
            return ObjectEditorManagerErrCode::SA_OK;
        }
        if (errCode == ObjectEditorManagerErrCode::SA_OK && !objectEditorFormats.empty()) {
            OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "use default app");
            errCode = HandleDefaultAppFormatPolicy(fileExt, objectEditorFormats, objectEditorFormat);
        }
    } else {
        errCode = HandleOperateHasOEid(document, objectEditorFormat);
    }
    return errCode;
}

ErrCode ObjectEditorManagerSystemAbility::StartObjectEditorExtension(
    std::unique_ptr<ObjectEditorDocument> &document,
    const sptr<IObjectEditorClientCallback> &objectEditorClientCallback,
    sptr<IRemoteObject> &oeExtensionRemoteObject,
    bool &isPackageExtension)
{
    auto start = std::chrono::steady_clock::now();
    if (document == nullptr || objectEditorClientCallback == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "invalid parameter");
        return ObjectEditorManagerErrCode::SA_INVALID_PARAMETER;
    }
    auto errCode = CheckIsAllowStartExtension(*document);
    if (errCode != ObjectEditorManagerErrCode::SA_CHECK_START_EXTENSION_OK) {
        return errCode;
    }
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "operation:%{public}d",
        document->GetOperateType());
    std::unique_ptr<ObjectEditorFormat> objectEditorFormat;
    errCode = GetObjectEditorFormat(*document, objectEditorFormat, isPackageExtension);
    if (isPackageExtension) {
        return ObjectEditorManagerErrCode::SA_OK;
    }
    if (errCode != ObjectEditorManagerErrCode::SA_OK || objectEditorFormat == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "get object editor format failed");
        return ObjectEditorManagerErrCode::SA_FIND_FORMAT_FAIL;
    }
    if (document->GetOperateType() == OperateType::CREATE_BY_FILE) {
        document->SetOEid(objectEditorFormat->oeid);
    }
    if (!GrantClientFileUriPermissionToServerExtension(*document, objectEditorFormat->bundleName)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "grant client file permission to server extension failed");
        return ObjectEditorManagerErrCode::SA_GRANT_PERMISSION_TO_SERVER_EXTENSION_FAILED;
    }
    bool isExceed = false;
    bool ret = ConnectObjectEditorExtAbility(objectEditorFormat, oeExtensionRemoteObject, isExceed);
    if (!ret || oeExtensionRemoteObject == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "connect object editor extension ability failed");
        return isExceed ? ObjectEditorManagerErrCode::SA_CONNECT_LIMIT_EXCEED :
            ObjectEditorManagerErrCode::SA_CONNECT_ABILITY_FAILED;
    }
    auto objectEditorExtensionProxy = iface_cast<ObjectEditorExtensionProxy>(oeExtensionRemoteObject);
    if (objectEditorExtensionProxy == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "object editor extension proxy is null");
        return ObjectEditorManagerErrCode::SA_CONNECT_EXTENSION_PROXY_IS_NULL;
    }
    std::string documentId = document->GetDocumentId();
    auto operateType = document->GetOperateType();
    std::string oeid = document->GetOEid();
    bool isLinking = document->GetLinking();
    std::string oriFileUri = document->GetOriFileUri().value_or("");
    std::string fileSuffix = SystemUtils::GetFileSuffix(oriFileUri);
    sptr<IRemoteObject> clientRemote = objectEditorClientCallback->AsObject();
    auto clientDeathRecipient = sptr<ObjectEditorClientDeathRecipient>::MakeSptr(documentId,
        oeExtensionRemoteObject);
    if (clientRemote == nullptr ||
        !clientRemote->AddDeathRecipient(clientDeathRecipient)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "add client death recipient failed");
    }
    uint32_t callerTokenId = IPCSkeleton::GetCallingTokenID();
    ErrCode proxyResult = objectEditorExtensionProxy->Initial(
        std::move(document), objectEditorClientCallback, callerTokenId);
    if (proxyResult != ERR_OK) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "start object editor extension failed");
        if (clientRemote != nullptr) {
            clientRemote->RemoveDeathRecipient(clientDeathRecipient);
        }
        if (proxyResult == EXTENSION_MODULE_LOAD_FAILED) {
            StopObjectEditorExtension(oeExtensionRemoteObject);
            return ObjectEditorManagerErrCode::SA_CONNECT_LIMIT_EXCEED;
        }
        return ObjectEditorManagerErrCode::SA_EXTENSION_REMOTE_SEND_FAILED;
    }
    auto end = std::chrono::steady_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count();
    if (operateType == OperateType::CREATE_BY_OEID || operateType == OperateType::CREATE_BY_FILE) {
        bool isFromFile = (operateType == OperateType::CREATE_BY_FILE);
        HiSysEventWrite(OBJECT_EDITOR, "CREATE_DOCUMENT", OHOS::HiviewDFX::HiSysEvent::EventType::STATISTIC,
            "OEID", oeid, "CREATEMODE", isFromFile ? "CREATE_BY_FILE" : "CREATE_BY_OEID",
            "FILEEXT", fileSuffix, "ISLINKING", isLinking, "ISPACKAGE", isPackageExtension, "DURATION", duration);
    }
    return ObjectEditorManagerErrCode::SA_OK;
}

ObjectEditorManagerErrCode ObjectEditorManagerSystemAbility::HandleOperateHasOEid(
    const ObjectEditorDocument &document,
    std::unique_ptr<ObjectEditorFormat> &objectEditorFormat)
{
    objectEditorFormat = std::make_unique<ObjectEditorFormat>();
    auto errCode = ObjectEditorManagerDatabase::GetInstance().GetObjectEditorFormatByOEid(
        document.GetOEid(), objectEditorFormat);
    if (errCode == ObjectEditorManagerErrCode::SA_DB_QUERY_EMPTY &&
        document.GetOperateType() == OperateType::EDIT) {
        std::string targetOEid;
        std::string minVersion;
        errCode = GetTargetOEid(document.GetOEid(), targetOEid, minVersion);
        if (errCode == ObjectEditorManagerErrCode::SA_OK && !targetOEid.empty() &&
            !minVersion.empty()) {
            errCode = ObjectEditorManagerDatabase::GetInstance().GetObjectEditorFormatByOEidAndMinVersion(
                targetOEid, minVersion, objectEditorFormat);
        }
    }
    return errCode;
}

ObjectEditorManagerErrCode ObjectEditorManagerSystemAbility::HandleDefaultAppFormatPolicy(
    const std::string &fileExt,
    std::vector<std::unique_ptr<ObjectEditorFormat>> &formats,
    std::unique_ptr<ObjectEditorFormat> &objectEditorFormat)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "fileExt: %{private}s", fileExt.c_str());
    std::string defaultAppBundleName;
    auto errCode = GetDefaultAppBundleNameByFileExt(fileExt, defaultAppBundleName);
    bool defaultAppFormatRegistered = false;
    if (errCode == ObjectEditorManagerErrCode::SA_OK && !defaultAppBundleName.empty() && !formats.empty()) {
        for (auto &format : formats) {
            if (format->bundleName == defaultAppBundleName) {
                objectEditorFormat = std::move(format);
                defaultAppFormatRegistered = true;
                OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "default app bundlename:%{public}s registered",
                    defaultAppBundleName.c_str());
                break;
            }
        }
    }
    if ((!defaultAppFormatRegistered || defaultAppBundleName.empty()) && !formats.empty()) {
        OBJECT_EDITOR_LOGW(ObjectEditorDomain::SA, "not default app use first format");
        objectEditorFormat = std::move(formats.front());
    } else {
        return errCode;
    }
    return ObjectEditorManagerErrCode::SA_OK;
}

ObjectEditorManagerErrCode ObjectEditorManagerSystemAbility::GetDefaultAppBundleNameByFileExt(
    const std::string &fileExt, std::string &bundleName)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "fileExt:%{private}s bundleName:%{public}s",
        fileExt.c_str(), bundleName.c_str());
    sptr<AppExecFwk::IDefaultApp> defaultAppProxy = AppExecFwk::CommonFunc::GetDefaultAppProxy();
    if (defaultAppProxy == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "get default app proxy failed");
        return ObjectEditorManagerErrCode::SA_BMS_QUERY_DEFAULT_LAUNCHER_APP_FAILED;
    }
    AppExecFwk::BundleInfo bundleInfo;
    auto errCode = defaultAppProxy->GetDefaultApplication(
        UserMgr::GetInstance().GetUserId(), fileExt, bundleInfo);
    if (errCode != ERR_OK && errCode != ERR_BUNDLE_MANAGER_DEFAULT_APP_NOT_EXIST) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "get default app bundlename failed");
        return ObjectEditorManagerErrCode::SA_BMS_QUERY_DEFAULT_LAUNCHER_APP_FAILED;
    }
    if (bundleInfo.name.empty()) {
        OBJECT_EDITOR_LOGW(ObjectEditorDomain::SA, "default app bundlename is empty");
    } else {
        bundleName = bundleInfo.name;
        OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "fileExt:%{private}s default app bundlename is %{public}s",
            fileExt.c_str(), bundleName.c_str());
    }
    return ObjectEditorManagerErrCode::SA_OK;
}

ObjectEditorManagerErrCode ObjectEditorManagerSystemAbility::CheckIsAllowStartExtension(
    const ObjectEditorDocument &document)
{
    if (!ObjectEditorConfig::GetInstance().IsSupportObjectEditor()) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "not supported");
        return ObjectEditorManagerErrCode::SA_CONNECT_LIMIT_EXCEED;
    }
    if (document.GetOperateType() == OperateType::UNKNOWN) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "unknown operation");
        return ObjectEditorManagerErrCode::SA_UNKNOWN_OPERATE;
    }
    if (!ObjectEditorManagerDatabase::GetInstance().Initted()) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "db not initted");
        return ObjectEditorManagerErrCode::SA_DB_ERR;
    }
    if (!CheckClientFileValid(document)) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "client file invalid");
        return ObjectEditorManagerErrCode::SA_CHECK_CLIENT_FILE_VALID_FAILED;
    }
    return ObjectEditorManagerErrCode::SA_CHECK_START_EXTENSION_OK;
}

ObjectEditorManagerErrCode ObjectEditorManagerSystemAbility::GetTargetOEid(const std::string &sourceOEid,
    std::string &targetOEid, std::string &minVersion)
{
    std::shared_lock lock(diversionMapMutex_);
    auto it = diversionMap_.find(sourceOEid);
    if (it == diversionMap_.end()) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "source oeid %{private}s get diversion failed",
            sourceOEid.c_str());
        return ObjectEditorManagerErrCode::SA_DIVERSION_QUERY_EMPTY;
    }
    targetOEid = it->second.targetOEid;
    minVersion = it->second.minVersion;
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "source oeid %{private}s get target oeid %{private}s "
        "min version %{private}s",
        sourceOEid.c_str(), targetOEid.c_str(), minVersion.c_str());
    return ObjectEditorManagerErrCode::SA_OK;
}

ErrCode ObjectEditorManagerSystemAbility::StopObjectEditorExtension(
    const std::string &documentId,
    const sptr<IRemoteObject> &oeExtensionRemoteObject, const bool &isPackageExtension)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "documentId:%{private}s package:%{public}d",
        documentId.c_str(), isPackageExtension);
    if (oeExtensionRemoteObject == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "invalid parameter");
        return ObjectEditorManagerErrCode::SA_INVALID_PARAMETER;
    }
    auto objectEditorExtensionProxy = iface_cast<ObjectEditorExtensionProxy>(oeExtensionRemoteObject);
    if (objectEditorExtensionProxy == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "object editor extension proxy is null");
        return ObjectEditorManagerErrCode::SA_CONNECT_EXTENSION_PROXY_IS_NULL;
    }
    bool isAllObjectsRemoved = false;
    uint32_t callerTokenId = IPCSkeleton::GetCallingTokenID();
    auto proxyResult = objectEditorExtensionProxy->Close(documentId, isAllObjectsRemoved, callerTokenId);
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "close result:%{public}d", proxyResult);
    if (!isAllObjectsRemoved && (proxyResult >= ObjectorEditorExtensionErrCode::EXTENSION_ERROR_START ||
        proxyResult == ObjectorEditorExtensionErrCode::EXTENSION_OK)) {
        OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "not all objects removed");
        return ObjectEditorManagerErrCode::SA_OK;
    }
    return StopObjectEditorExtension(oeExtensionRemoteObject);
}

ErrCode ObjectEditorManagerSystemAbility::StopObjectEditorExtension(
    const sptr<IRemoteObject> &oeExtensionRemoteObject)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "in");
    std::lock_guard<std::mutex> lock(connectionMapMutex_);
    auto it = connectionMap_.find(oeExtensionRemoteObject);
    if (it == connectionMap_.end()) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "object editor extension proxy not found");
        return ObjectEditorManagerErrCode::SA_NOT_FOUND_ABILITY_BY_REMOTE_OBJECT;
    }
    auto connection = it->second;
    ErrCode errCode = ObjectEditorManagerErrCode::SA_OK;
    if (connection != nullptr) {
        errCode = connection->StopConnect();
        errCode = errCode != ObjectEditorManagerErrCode::SA_DISCONNECT_ABILITY_SUCCEED ?
            errCode : ObjectEditorManagerErrCode::SA_OK;
    }
    return errCode;
}

bool ObjectEditorManagerSystemAbility::LocaleIsValid(const std::string &locale)
{
    if (locale.empty()) {
        return true;
    }
#ifdef SUPPORT_GRAPHICS
    Global::Resource::RState rState = Global::Resource::RState::SUCCESS;
    Locale *parsedLocale = Global::Resource::BuildFromString(locale.c_str(), '-', rState);
    if (parsedLocale != nullptr) {
        delete parsedLocale;
    }
    if (rState != Global::Resource::RState::SUCCESS) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA,
            "locale is invalid, locale:%{private}s, rState:%{public}d", locale.c_str(), rState);
        return false;
    }
#endif
    return true;
}

ErrCode ObjectEditorManagerSystemAbility::GetOEidByFileExtension(const std::string &oeid,
    std::string &fileExtension)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "in");
    return ObjectEditorManagerErrCode::SA_OK;
}

ErrCode ObjectEditorManagerSystemAbility::GetIconByOEid(const std::string &oeid, std::string &resourceId)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "in");
    return ObjectEditorManagerErrCode::SA_OK;
}

ErrCode ObjectEditorManagerSystemAbility::GetFormatName(const std::string &oeid, const std::string &locale,
    std::string &formatName)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "in");
    return ObjectEditorManagerErrCode::SA_OK;
}

ErrCode ObjectEditorManagerSystemAbility::GetObjectEditorFormatByOEidAndLocale(const std::string &oeid,
    const std::string &locale, std::unique_ptr<ObjectEditorFormat> &format)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "oeid: %{private}s, locale: %{private}s",
        oeid.c_str(), locale.c_str());
    if (!LocaleIsValid(locale)) {
        return ObjectEditorManagerErrCode::SA_INVALID_PARAMETER;
    }
    return ObjectEditorManagerDatabase::GetInstance().GetObjectEditorFormatByOEidAndLocale(oeid,
        locale, format);
}

ErrCode ObjectEditorManagerSystemAbility::GetObjectEditorFormatsByLocale(const std::string &locale,
    std::vector<std::unique_ptr<ObjectEditorFormat>> &formats)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "locale: %{private}s", locale.c_str());
    if (!LocaleIsValid(locale)) {
        return ObjectEditorManagerErrCode::SA_INVALID_PARAMETER;
    }
    return ObjectEditorManagerDatabase::GetInstance().GetObjectEditorFormatsByLocale(locale, formats);
}

ErrCode ObjectEditorManagerSystemAbility::StartUIAbility(const std::unique_ptr<AAFwk::Want> &want,
    sptr<IRemoteObject> extensionToken, int32_t clientPid)
{
    if (want == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "want is null");
        return ObjectEditorManagerErrCode::SA_INVALID_PARAMETER;
    }
    std::string callerBundleName = GetCallerBundleName();
    if (callerBundleName.empty()) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "caller bundle name is empty");
        return ObjectEditorManagerErrCode::SA_INVALID_PARAMETER;
    }
    std::string wantBundleName = want->GetElement().GetBundleName();
    if (wantBundleName != callerBundleName) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "bundle name mismatch, want: %{private}s, caller: %{private}s",
            wantBundleName.c_str(), callerBundleName.c_str());
        return ObjectEditorManagerErrCode::SA_INVALID_PARAMETER;
    }
    if (want->GetElement().GetAbilityName().empty()) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "want ability name is empty");
        return ObjectEditorManagerErrCode::SA_INVALID_PARAMETER;
    }
    ErrCode err = CheckStartUIAbilityCaller(extensionToken, callerBundleName, clientPid);
    if (err != ObjectEditorManagerErrCode::SA_OK) {
        return err;
    }
    SanitizeForwardedWant(want);
    return LaunchUIAbility(want, extensionToken, clientPid);
}

ErrCode ObjectEditorManagerSystemAbility::CheckStartUIAbilityCaller(sptr<IRemoteObject> extensionToken,
    const std::string &callerBundleName, int32_t clientPid)
{
    if (extensionToken == nullptr || clientPid <= 0) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "extension token is nullptr or client pid is invalid");
        return ObjectEditorManagerErrCode::SA_INVALID_PARAMETER;
    }
    // The caller must be an OE extension this SA actually connected for that
    // client: match the connection map by the caller's own bundle (an
    // extension process calls this with its own identity) and the client pid
    // recorded when the connection was established. Rejects stale or
    // disconnected extension processes before anything is forwarded under
    // the SA's system identity. Pure field reads under the leaf map mutex,
    // same shape as CheckConnectionLimit (constitution 20).
    std::lock_guard<std::mutex> lock(connectionMapMutex_);
    for (const auto &pair : connectionMap_) {
        if (pair.second == nullptr) {
            continue;
        }
        if (pair.second->GetExtensionBundleName() == callerBundleName &&
            pair.second->GetClientPid() == clientPid) {
            return ObjectEditorManagerErrCode::SA_OK;
        }
    }
    OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA,
        "no live connection for caller bundle %{private}s with client pid %{public}d",
        callerBundleName.c_str(), clientPid);
    return ObjectEditorManagerErrCode::SA_INVALID_PARAMETER;
}

void ObjectEditorManagerSystemAbility::SanitizeForwardedWant(const std::unique_ptr<AAFwk::Want> &want)
{
    // The Want is caller-controlled but forwarded under the SA's system identity:
    // strip the params only clears for non-system callers, plus the SA-internal
    // launch-mode control key the target ability must never observe. The
    // launch-mode key itself survives this pass: LaunchUIAbility reads it to
    // select the forwarding path.
    want->RemoveParam(WINDOW_PARAM_SUGGESTION_SOURCE);
    want->RemoveParam(WINDOW_PARAM_APP_LABEL);
    want->RemoveParam(WINDOW_PARAM_SOURCE_BUNDLE_NAME);
    want->RemoveParam(WINDOW_PARAM_SOURCE_ABILITY_NAME);
    // RemoveUnauthorizedLaunchReasonMessage drops the whitelisted launch-reason
    // message unless the caller holds PERMISSION_SET_LAUNCH_REASON_MESSAGE or is a
    // system app or SA; forwarded under this SA's identity a client value would
    // survive into the target's LaunchParam attribution. The editor flow never sets
    // it, so strip it fail-closed.
    want->RemoveParam(Want::PARM_LAUNCH_REASON_MESSAGE);
    // AbilityManagerStub::SanitizeWantParams clears the origin-string flag
    // and re-runs the Uri scheme validation only for non-SA, non-system-app
    // callers; forwarded under this SA's identity the flag would pass the raw,
    // unvalidated uri through to the target. Mirror that interception here:
    // drop the flag, then re-set the uri so the Uri constructor re-runs scheme
    // validation (non-standard scheme is cleared, valid uri is kept).
    if (want->GetBoolParam(Want::PARAM_SET_URI_WITH_ORIGIN_STRING, false)) {
        want->RemoveParam(Want::PARAM_SET_URI_WITH_ORIGIN_STRING);
        want->SetUri(want->GetUriString());
    }
}

ErrCode ObjectEditorManagerSystemAbility::LaunchUIAbility(const std::unique_ptr<AAFwk::Want> &want,
    const sptr<IRemoteObject> &extensionToken, int32_t clientPid)
{
    auto abilityManagerClient = AAFwk::AbilityManagerClient::GetInstance();
    if (abilityManagerClient == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "ability manager client is null");
        return ObjectEditorManagerErrCode::SA_START_UIABILITY_FAILED;
    }
    // The SA-internal launch-mode control key selects the forwarding path.
    bool isSameProc = want->GetBoolParam(CONTENT_EMBED_SAME_PROCESS_FLAG, true);
    ErrCode err = ERR_OK;
    if (isSameProc) {
        // Embedded path: the dedicated entry point's validation chain enforces the
        // caller identity (OESA uid + content-embed extension token), the want
        // bundle match, the UIAbility-only target type and the host-process
        // foreground state.
        std::string specifiedFlag = want->GetParams().GetStringParam("specifiedFlag");
        OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "specifiedFlag: %{private}s", specifiedFlag.c_str());
        err = abilityManagerClient->StartAbilityByOEExt(*want, extensionToken, clientPid, specifiedFlag);
    } else {
        // Standalone (non-embedded) path keeps the plain StartAbility call, which
        // runs under the SA's system identity: ability resolves no callerToken for it
        // and exempts it from the background-start rules a normal caller would
        // face, so nothing on the side ability constrains it. Gate it locally to match
        // the embedded path's guarantees: UIAbility (PAGE) target only, client
        // process foreground.
        AppExecFwk::AbilityInfo abilityInfo;
        if (!ObjectEditorBmsUtils::QueryAbilityInfo(*want, abilityInfo) ||
            abilityInfo.type != AppExecFwk::AbilityType::PAGE) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "target is not a UIAbility or cannot be resolved");
            return ObjectEditorManagerErrCode::SA_INVALID_PARAMETER;
        }
        if (!IsProcessForeground(clientPid)) {
            OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "client process is not foreground, pid: %{public}d", clientPid);
            return ObjectEditorManagerErrCode::SA_START_UIABILITY_FAILED;
        }
        err = abilityManagerClient->StartAbility(*want, ILLEGAL_REQUEST_CODE, UserMgr::GetInstance().GetUserId());
    }
    if (err != ERR_OK) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "failed:%{public}d", err);
        return ObjectEditorManagerErrCode::SA_START_UIABILITY_FAILED;
    }
    return ObjectEditorManagerErrCode::SA_OK;
}

// noinline: tests hook this via the Stub address patch; an inlined copy at its
// call site (LaunchUIAbility) would bypass the patch (same-DSO call is
// inlinable under LTO).
__attribute__((noinline)) bool ObjectEditorManagerSystemAbility::IsProcessForeground(int32_t clientPid)
{
    AppExecFwk::AppMgrClient appMgrClient;
    AppExecFwk::RunningProcessInfo processInfo;
    int32_t result = appMgrClient.GetRunningProcessInfoByPid(clientPid, processInfo);
    if (result != ERR_OK) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "get running process info failed: %{public}d, pid: %{public}d",
            result, clientPid);
        return false;
    }
    return processInfo.state_ == AppExecFwk::AppProcessState::APP_STATE_FOREGROUND;
}

bool ObjectEditorManagerSystemAbility::CheckClientFileValid(const ObjectEditorDocument &document)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "in");
    if ((!document.GetTmpFileUri().has_value() && !document.GetLinking()) ||
        document.GetSnapshotUri().empty()) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "uri is empty");
        return false;
    }
    std::vector<std::string> uriVec;
    if (!document.GetLinking()) {
        uriVec.push_back(document.GetTmpFileUri().value());
    }
    uriVec.push_back(document.GetSnapshotUri());
    if (document.GetOperateType() == OperateType::CREATE_BY_FILE && document.GetNativeFileUri().has_value()) {
        if (document.GetLinking()) {
            if (SystemUtils::IsAppSandboxPath(document.GetNativeFileUri().value())) {
                OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "link not support sandbox");
                return false;
            }
#ifndef IS_EMULATOR
            uriVec.push_back(document.GetNativeFileUri().value());
#endif
        } else {
            uriVec.push_back(document.GetNativeFileUri().value());
        }
    }
    auto tokenId = IPCSkeleton::GetCallingTokenID();
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "tokenId = %{private}d", tokenId);
    auto readAndWritePermission = Want::FLAG_AUTH_READ_URI_PERMISSION |
        Want::FLAG_AUTH_WRITE_URI_PERMISSION;
    std::vector<bool> uriVecHasPermission = UriPermissionManagerClient::GetInstance()
        .CheckUriAuthorization(uriVec, readAndWritePermission, tokenId);
    if (uriVecHasPermission.size() != uriVec.size()) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "size mismatch");
        return false;
    }
    auto it = std::find_if(uriVecHasPermission.begin(), uriVecHasPermission.end(),
        [](bool hasPermission) { return !hasPermission; });
    return it == uriVecHasPermission.end();
}

bool ObjectEditorManagerSystemAbility::GrantClientFileUriPermissionToServerExtension(
    const ObjectEditorDocument &document, const std::string &targetBundleName)
{
    std::vector<Uri> uriList;
    if (document.GetTmpFileUri().has_value() && !document.GetLinking()) {
        uriList.push_back(Uri(document.GetTmpFileUri().value()));
    }
    if (!document.GetSnapshotUri().empty()) {
        uriList.push_back(Uri(document.GetSnapshotUri()));
    }
    if (document.GetOperateType() == OperateType::CREATE_BY_FILE) {
        if (document.GetNativeFileUri().has_value()) {
            uriList.push_back(Uri(document.GetNativeFileUri().value()));
        }
    }
    auto readAndWritePermission = Want::FLAG_AUTH_READ_URI_PERMISSION |
        Want::FLAG_AUTH_WRITE_URI_PERMISSION;
    uint32_t callerTokenId = IPCSkeleton::GetCallingTokenID();
    int32_t ret = UriPermissionManagerClient::GetInstance().GrantUriPermission(uriList,
        readAndWritePermission, targetBundleName, APP_INDEX_MAIN, callerTokenId);
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "GrantUriPermission ret:%{public}d", ret);
    return ret == 0;
}

void ObjectEditorManagerSystemAbilityConnectionStatusCallback::OnConnectionStatusChanged(
    sptr<IRemoteObject> &remoteObject, const ObjectEditorConnectionStatus status)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "status:%{public}d", status);
    if (status != ObjectEditorConnectionStatus::STATUS_DISCONNECTED) {
        return;
    }
    std::lock_guard<std::mutex> lock(ObjectEditorManagerSystemAbility::connectionMapMutex_);
    ObjectEditorManagerSystemAbility::connectionMap_.erase(remoteObject);
}

bool ObjectEditorManagerSystemAbility::CheckConnectionLimit(const std::string &clientBundleName,
    std::unique_ptr<ObjectEditorFormat> &format, sptr<IRemoteObject> &remoteObject)
{
    if (format == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "format is null");
        return false;
    }
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "clientBundleName:%{private}s", clientBundleName.c_str());
    std::lock_guard<std::mutex> lock(connectionMapMutex_);
    int32_t count = 0;
    for (const auto &pair : connectionMap_) {
        if (pair.second == nullptr) {
            continue;
        }
        if (pair.second->GetExtensionBundleName() != format->bundleName) {
            count++;
            if (count >= MAX_CONNECTION_COUNT) {
                OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "max connection count reached");
                return false;
            }
        } else if (pair.second->IsExtensionAbilityMatch(format->moduleName, format->abilityName)) {
            if (pair.second->GetClientBundleName() != clientBundleName) {
                OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "extension client bundle name %{private}s not match",
                    pair.second->GetClientBundleName().c_str());
                return false;
            }
            remoteObject = pair.first;
            return true;
        }
    }
    return true;
}

std::string ObjectEditorManagerSystemAbility::GetCallerBundleName()
{
    uint32_t callerToken = IPCSkeleton::GetCallingTokenID();
    Security::AccessToken::HapTokenInfo hapTokenInfo;
    ErrCode ret = Security::AccessToken::AccessTokenKit::GetHapTokenInfo(callerToken, hapTokenInfo);
    if (ret != ERR_OK) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::DATABASE, "GetHapTokenInfo failed");
        return "";
    }
    return hapTokenInfo.bundleName;
}

bool ObjectEditorManagerSystemAbility::ConnectObjectEditorExtAbility(
    std::unique_ptr<ObjectEditorFormat> &format, sptr<IRemoteObject> &remoteObject,
    bool &isExceed)
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "in");
    if (format == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "format is null");
        return false;
    }
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "%{public}s/%{public}s/%{public}s",
        format->bundleName.c_str(), format->moduleName.c_str(), format->abilityName.c_str());
    std::string clientBundleName = GetCallerBundleName();
    if (clientBundleName.empty()) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "client bundle name is empty");
        return false;
    }
    // hold connectMutex_ across CheckConnectionLimit + StartConnect + the connectionMap_ insert so the
    // check-then-insert is atomic. Two concurrent StartObjectEditorExtension
    // IPCs for the same extension used to interleave here: both checks missed
    // the map, both created an ObjectEditorConnection, and the second insert
    // overwrote the first entry - the overwritten connection's timer thread
    // kept running on the orphaned object and later disconnected the live
    // extension. Serialized, the second request finds the first connection
    // (in flight or inserted) and reuses it. Held across StartConnect's
    // wait on purpose: concurrent connect requests for the same extension
    // must wait for the in-flight one anyway, and connectionMapMutex_ itself
    // is never held across the binder wait (erase/stop/idle paths stay
    // unblocked). connectMutex_ -> connectionMapMutex_ is the only nesting.
    std::lock_guard<std::mutex> connectLock(connectMutex_);
    if (!CheckConnectionLimit(clientBundleName, format, remoteObject)) {
        isExceed = true;
        return false;
    }
    if (remoteObject != nullptr) {
        OBJECT_EDITOR_LOGI(ObjectEditorDomain::SA, "ability already connect");
        return true;
    }
    sptr<ObjectEditorConnection> connection = sptr<ObjectEditorConnection>::MakeSptr();
    if (connection == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "connection is null");
        return false;
    }
    std::shared_ptr<ObjectEditorManagerSystemAbilityConnectionStatusCallback> callback =
        std::make_shared<ObjectEditorManagerSystemAbilityConnectionStatusCallback>();
    connection->RegisterConnectionStatusCallback(callback);
    connection->SetClientBundleName(clientBundleName);
    auto ret = connection->StartConnect(format->bundleName, format->abilityName,
        format->moduleName, remoteObject);
    if (ret != ObjectEditorManagerErrCode::SA_CONNECT_ABILITY_SUCCEED || remoteObject == nullptr) {
        OBJECT_EDITOR_LOGE(ObjectEditorDomain::SA, "Connect failed, ret = %{public}d", ret);
        return false;
    }
    std::lock_guard<std::mutex> lock(connectionMapMutex_);
    connectionMap_[remoteObject] = connection;
    return true;
}
// LCOV_EXCL_STOP
} // namespace ObjectEditor
} // namespace OHOS
