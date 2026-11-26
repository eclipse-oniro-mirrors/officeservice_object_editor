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
#include <chrono>
#include <thread>
#include "mock_object_editor_client.h"
#include "mock_object_editor_client_callback.h"
#include "mock_i_remote_object.h"
#include "mock_object_editor_manager_stub.h"
#include "mock_object_editor_service.h"
#include "mock_system_ability_manager.h"
#include "stub.h"
#include "iservice_registry.h"
#include "object_editor_manager_proxy.h"
#include "application_context.h"
#include "mock_hilog.h"

using namespace testing;
using namespace testing::ext;

namespace OHOS {
namespace ObjectEditor {

class ObjectEditorClientTest : public testing::Test {
public:
    static void SetUpTestCase();
    static void TearDownTestCase();
    void SetUp();
    void TearDown();
    std::unique_ptr<ObjectEditorClient> client_;
    std::unique_ptr<ObjectEditorLoadCallback> oeCallback_;
    std::unique_ptr<ObjectEditorAbilityListener> listener_;
};

void ObjectEditorClientTest::SetUpTestCase()
{
}

void ObjectEditorClientTest::TearDownTestCase()
{
}

void ObjectEditorClientTest::SetUp()
{
    client_ = std::make_unique<ObjectEditorClient>();
    oeCallback_ = std::make_unique<ObjectEditorLoadCallback>();
    listener_ = std::make_unique<ObjectEditorAbilityListener>();
}

void ObjectEditorClientTest::TearDown()
{
    client_ = nullptr;
    oeCallback_ = nullptr;
    listener_ = nullptr;
}


namespace {

sptr<IObjectEditorManager> GetIObjectEditorManager_stub()
{
    return nullptr;
}

MockObjectEditorManagerStub* GetMockProxy()
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::CLIENT, "in");
    static MockObjectEditorManagerStub* mockProxy = new MockObjectEditorManagerStub();
    return mockProxy;
}

sptr<IObjectEditorManager> MockGetIObjectEditorManager()
{
    OBJECT_EDITOR_LOGI(ObjectEditorDomain::CLIENT, "in");
    static sptr<IObjectEditorManager> saProxy((IObjectEditorManager*)GetMockProxy());
    return saProxy;
}

ErrCode MockPrepareFiles()
{
    return ObjectEditorClientErrCode::CLIENT_OK;
}

[[maybe_unused]] ErrCode MockPrepareFilesFail()
{
    return ObjectEditorClientErrCode::CLIENT_UNKNOWN_OPERATE;
}

sptr<ISystemAbilityManager> MockGetSystemAbilityManager()
{
    return nullptr;
}

[[maybe_unused]] void MockGetAbilityManager() {}

[[maybe_unused]] std::shared_ptr<OHOS::AbilityRuntime::ApplicationContext> MockGetApplicationContext()
{
    return std::make_shared<OHOS::AbilityRuntime::ApplicationContext>();
}

// bug11 (CONC-20261008) regression-test constants and helpers.
constexpr int32_t TEST_LOAD_CALLBACK_WAIT_MS = 3000; // bound for samgr callback capture
constexpr int32_t TEST_LOAD_DIED_ROUNDS = 100;       // concurrent load/die stress rounds
constexpr int32_t TEST_LISTENER_RACE_ROUNDS = 200;   // bug12 subscribe/unsubscribe stress rounds

// A proxy-looking remote for GetObjectEditorProxy: iface_cast resolves the
// broker through BrokerRegistration (the proxy registers itself), so only the
// death-recipient methods need mock defaults.
sptr<MockIRemoteObject> MakeManagerRemote()
{
    auto remote = sptr<MockIRemoteObject>::MakeSptr();
    EXPECT_NE(remote, nullptr);
    ON_CALL(*remote, IsProxyObject()).WillByDefault(Return(true));
    ON_CALL(*remote, AddDeathRecipient(_)).WillByDefault(Return(true));
    ON_CALL(*remote, RemoveDeathRecipient(_)).WillByDefault(Return(true));
    return remote;
}

/**
 * @tc.name SubscribeSystemAbility_001
 * @tc.desc Test SubscribeSystemAbility method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, SubscribeSystemAbility_001, TestSize.Level1)
{
    client_->saStatusListener_ = sptr<MockISystemAbilityStatusChange>::MakeSptr();
    client_->SubscribeSystemAbility();
    EXPECT_NE(client_->saStatusListener_, nullptr);
}

/**
 * @tc.name SubscribeSystemAbility_002
 * @tc.desc Test SubscribeSystemAbility method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, SubscribeSystemAbility_002, TestSize.Level1)
{
    client_->saStatusListener_ = sptr<MockISystemAbilityStatusChange>::MakeSptr();
    Stub stub;
    stub.set(ADDR(&SystemAbilityManagerClient::GetSystemAbilityManager), MockGetSystemAbilityManager);
    client_->SubscribeSystemAbility();
    EXPECT_NE(client_->saStatusListener_, nullptr);
}

/**
 * @tc.name SubscribeSystemAbility_003
 * @tc.desc Test SubscribeSystemAbility method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, SubscribeSystemAbility_003, TestSize.Level1)
{
    client_->SubscribeSystemAbility();
    EXPECT_NE(client_->saStatusListener_, nullptr);
}

/**
 * @tc.name SubscribeSystemAbility_004
 * @tc.desc Test concurrent SubscribeSystemAbility and UnsubscribeSystemAbility keep listener consistent (bug12)
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, SubscribeSystemAbility_004, TestSize.Level1)
{
    InitMockSystemAbilityManager();
    for (int32_t i = 0; i < TEST_LISTENER_RACE_ROUNDS; ++i) {
        std::thread subscriber([this]() { client_->SubscribeSystemAbility(); });
        std::thread unsubscriber([this]() { client_->UnsubscribeSystemAbility(); });
        subscriber.join();
        unsubscriber.join();
    }
    // After the hammer, the listener state must follow single-threaded
    // operations deterministically: subscribe keeps it (mock returns ERR_OK),
    // unsubscribe clears it. Pre-fix the two paths raced on the sptr without
    // any common lock (bug12, CONC-20261008).
    client_->SubscribeSystemAbility();
    EXPECT_NE(client_->saStatusListener_, nullptr);
    client_->UnsubscribeSystemAbility();
    EXPECT_EQ(client_->saStatusListener_, nullptr);
    ResetMockSystemAbilityManager();
}

/**
 * @tc.name UnsubscribeSystemAbility_001
 * @tc.desc Test UnsubscribeSystemAbility method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, UnsubscribeSystemAbility_001, TestSize.Level1)
{
    client_->saStatusListener_ = nullptr;
    client_->UnsubscribeSystemAbility();
    EXPECT_EQ(client_->saStatusListener_, nullptr);
}

/**
 * @tc.name UnsubscribeSystemAbility_002
 * @tc.desc Test UnsubscribeSystemAbility method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, UnsubscribeSystemAbility_002, TestSize.Level1)
{
    client_->saStatusListener_ = sptr<MockISystemAbilityStatusChange>::MakeSptr();
    client_->UnsubscribeSystemAbility();
    EXPECT_NE(client_->saStatusListener_, nullptr);
}

/**
 * @tc.name UnsubscribeSystemAbility_003
 * @tc.desc Test UnsubscribeSystemAbility method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, UnsubscribeSystemAbility_003, TestSize.Level1)
{
    client_->saStatusListener_ = sptr<MockISystemAbilityStatusChange>::MakeSptr();
    Stub stub;
    stub.set(ADDR(&SystemAbilityManagerClient::GetSystemAbilityManager), MockGetSystemAbilityManager);
    client_->UnsubscribeSystemAbility();
    EXPECT_NE(client_->saStatusListener_, nullptr);
}

/**
 * @tc.name UnsubscribeSystemAbility_004
 * @tc.desc Test concurrent SubscribeSystemAbility and SARegCleanUp keep listener consistent (bug12)
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, UnsubscribeSystemAbility_004, TestSize.Level1)
{
    InitMockSystemAbilityManager();
    // Mirrors the SA-removal interleaving: the samgr status-callback thread
    // runs OnRemoveSystemAbility -> SARegCleanUp, whose UnsubscribeSystemAbility
    // call happens after the proxyMutex_ scope ends, racing the caller thread's
    // SubscribeSystemAbility.
    for (int32_t i = 0; i < TEST_LISTENER_RACE_ROUNDS; ++i) {
        std::thread subscriber([this]() { client_->SubscribeSystemAbility(); });
        std::thread cleaner([this]() { client_->SARegCleanUp(); });
        subscriber.join();
        cleaner.join();
    }
    client_->SubscribeSystemAbility();
    EXPECT_NE(client_->saStatusListener_, nullptr);
    client_->SARegCleanUp();
    EXPECT_EQ(client_->saStatusListener_, nullptr);
    ResetMockSystemAbilityManager();
}

/**
 * @tc.name OnAddSystemAbility_001
 * @tc.desc Test OnAddSystemAbility method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, OnAddSystemAbility_001, TestSize.Level1)
{
    int32_t systemAbilityId = 0;
    const std::string deviceId;
    listener_->OnAddSystemAbility(systemAbilityId, deviceId);
}

/**
 * @tc.name OnAddSystemAbility_002
 * @tc.desc Test OnAddSystemAbility method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, OnAddSystemAbility_002, TestSize.Level1)
{
    int32_t systemAbilityId = OBJECT_EDITOR_SERVICE_SA_ID;
    const std::string deviceId;
    listener_->OnAddSystemAbility(systemAbilityId, deviceId);
}

/**
 * @tc.name OnRemoveSystemAbility_001
 * @tc.desc Test OnRemoveSystemAbility method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, OnRemoveSystemAbility_001, TestSize.Level1)
{
    int32_t systemAbilityId = 0;
    const std::string deviceId;
    listener_->OnRemoveSystemAbility(systemAbilityId, deviceId);
}

/**
 * @tc.name OnRemoveSystemAbility_002
 * @tc.desc Test OnRemoveSystemAbility method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, OnRemoveSystemAbility_002, TestSize.Level1)
{
    int32_t systemAbilityId = OBJECT_EDITOR_SERVICE_SA_ID;
    const std::string deviceId;
    listener_->OnRemoveSystemAbility(systemAbilityId, deviceId);
}

/**
 * @tc.name GetObjectEditorProxy_001
 * @tc.desc Test GetObjectEditorProxy method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, GetObjectEditorProxy_001, TestSize.Level1)
{
    const sptr<MockIRemoteObject> object;
    client_->oeSAProxy_ = sptr<IObjectEditorManager>((IObjectEditorManager*)new MockObjectEditorManagerStub());
    auto res = client_->GetObjectEditorProxy(object);
    EXPECT_NE(res, nullptr);
}

/**
 * @tc.name GetObjectEditorProxy_002
 * @tc.desc Test GetObjectEditorProxy method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, GetObjectEditorProxy_002, TestSize.Level1)
{
    const sptr<MockIRemoteObject> object = nullptr;
    client_->oeSAProxy_ = nullptr;
    auto res = client_->GetObjectEditorProxy(object);
    EXPECT_EQ(res, nullptr);
}

/**
 * @tc.name InitLoadState_001
 * @tc.desc Test InitLoadState method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, InitLoadState_001, TestSize.Level1)
{
    client_->InitLoadState();
    EXPECT_EQ(client_->loadState_, false);
}

/**
 * @tc.name WaitLoadStateChange_001
 * @tc.desc Test WaitLoadStateChange method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, WaitLoadStateChange_001, TestSize.Level1)
{
    auto res = client_->WaitLoadStateChange();
    EXPECT_EQ(res, false);
}

/**
 * @tc.name OnLoadSystemAbilitySuccess_001
 * @tc.desc Test OnLoadSystemAbilitySuccess method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, OnLoadSystemAbilitySuccess_001, TestSize.Level1)
{
    logMsg.clear();
    LOG_SetCallback(MyLogCallback);
    int32_t systemAbilityId = 0;
    const sptr<IRemoteObject> object = nullptr;
    oeCallback_->OnLoadSystemAbilitySuccess(systemAbilityId, object);
    EXPECT_TRUE(logMsg.find("sa id invalid") != std::string::npos);
}

/**
 * @tc.name OnLoadSystemAbilitySuccess_002
 * @tc.desc Test OnLoadSystemAbilitySuccess method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, OnLoadSystemAbilitySuccess_002, TestSize.Level1)
{
    logMsg.clear();
    LOG_SetCallback(MyLogCallback);
    int32_t systemAbilityId = OBJECT_EDITOR_SERVICE_SA_ID;
    const sptr<IRemoteObject> object = nullptr;
    oeCallback_->OnLoadSystemAbilitySuccess(systemAbilityId, object);
    EXPECT_TRUE(logMsg.find("remoteObject is null") != std::string::npos);
}

/**
 * @tc.name OnLoadSystemAbilityFail_001
 * @tc.desc Test OnLoadSystemAbilityFail method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, OnLoadSystemAbilityFail_001, TestSize.Level1)
{
    logMsg.clear();
    LOG_SetCallback(MyLogCallback);
    int32_t systemAbilityId = 0;
    oeCallback_->OnLoadSystemAbilityFail(systemAbilityId);
    EXPECT_TRUE(logMsg.find("sa id invalid") != std::string::npos);
}

/**
 * @tc.name OnLoadSystemAbilityFail_002
 * @tc.desc Test OnLoadSystemAbilityFail method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, OnLoadSystemAbilityFail_002, TestSize.Level1)
{
    logMsg.clear();
    LOG_SetCallback(MyLogCallback);
    int32_t systemAbilityId = OBJECT_EDITOR_SERVICE_SA_ID;
    oeCallback_->OnLoadSystemAbilityFail(systemAbilityId);
}

/**
 * @tc.name LoadSystemAbilitySuccess_001
 * @tc.desc Test LoadSystemAbilitySuccess method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, LoadSystemAbilitySuccess_001, TestSize.Level1)
{
    const sptr<IRemoteObject> object = nullptr;
    client_->LoadSystemAbilitySuccess(object);
    EXPECT_EQ(client_->loadState_, true);
}

/**
 * @tc.name LoadSystemAbilitySuccess_002
 * @tc.desc Test LoadSystemAbilitySuccess wakes all concurrent waiters (notify_all, bug11)
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, LoadSystemAbilitySuccess_002, TestSize.Level1)
{
    client_->InitLoadState();
    std::atomic<int32_t> woke = 0;
    std::thread waiter1([this, &woke]() {
        if (client_->WaitLoadStateChange()) {
            woke.fetch_add(1);
        }
    });
    std::thread waiter2([this, &woke]() {
        if (client_->WaitLoadStateChange()) {
            woke.fetch_add(1);
        }
    });
    client_->LoadSystemAbilitySuccess(MakeManagerRemote());
    waiter1.join();
    waiter2.join();
    // Both waiters must observe loadState_ and return true, no matter whether
    // they blocked before the publish or entered after it. notify_one would
    // leave one of them blocked until LOAD_TIMEOUT_MS and returning false.
    EXPECT_EQ(woke.load(), 2);
}

/**
 * @tc.name LoadSystemAbilitySuccess_003
 * @tc.desc Test concurrent LoadSystemAbilitySuccess and OnRemoteDied keep proxy state consistent (bug11)
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, LoadSystemAbilitySuccess_003, TestSize.Level1)
{
    sptr<MockIRemoteObject> remote = MakeManagerRemote();
    for (int32_t i = 0; i < TEST_LOAD_DIED_ROUNDS; ++i) {
        std::thread loader([this, &remote]() { client_->LoadSystemAbilitySuccess(remote); });
        std::thread dier([this, &remote]() { client_->OnRemoteDied(remote); });
        loader.join();
        dier.join();
    }
    // After the hammer, one uncontended publish must leave a usable proxy pair.
    client_->LoadSystemAbilitySuccess(remote);
    EXPECT_NE(client_->oeSAProxy_, nullptr);
    EXPECT_NE(client_->deathRecipient_, nullptr);
    // SARegCleanUp must unregister the death recipient via its local snapshot
    // and clear both members under proxyMutex_.
    EXPECT_CALL(*remote, RemoveDeathRecipient(_)).Times(1).WillOnce(Return(true));
    client_->SARegCleanUp();
    EXPECT_EQ(client_->oeSAProxy_, nullptr);
    EXPECT_EQ(client_->deathRecipient_, nullptr);
}

/**
 * @tc.name LoadSystemAbilityFail_001
 * @tc.desc Test LoadSystemAbilityFail method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, LoadSystemAbilityFail_001, TestSize.Level1)
{
    client_->LoadSystemAbilityFail();
    EXPECT_EQ(client_->loadState_, false);
}

/**
 * @tc.name OnRemoteDied_001
 * @tc.desc Test OnRemoteDied method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, OnRemoteDied_001, TestSize.Level1)
{
    const wptr<MockIRemoteObject> object = nullptr;
    client_->OnRemoteDied(object);
}

/**
 * @tc.name GetIObjectEditorManager_001
 * @tc.desc Test GetIObjectEditorManager method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, GetIObjectEditorManager_001, TestSize.Level1)
{
    client_->oeSAProxy_ = sptr<IObjectEditorManager>((IObjectEditorManager*)new MockObjectEditorManagerStub());
    auto res = client_->GetIObjectEditorManager();
    EXPECT_NE(res, nullptr);
}

/**
 * @tc.name GetIObjectEditorManager_002
 * @tc.desc Test GetIObjectEditorManager returns the proxy after an async load (bug11)
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, GetIObjectEditorManager_002, TestSize.Level1)
{
    InitMockSystemAbilityManager();
    SetMockSaMgrNull(false);
    ResetCapturedLoadSystemAbilityCallback();
    sptr<MockIRemoteObject> remote = MakeManagerRemote();
    sptr<IObjectEditorManager> result = nullptr;
    std::thread caller([this, &result]() { result = client_->GetIObjectEditorManager(); });
    // Wait until the client handed its load callback to samgr; firing the
    // publish earlier would let InitLoadState race the notification.
    int32_t waitedMs = 0;
    while (GetCapturedLoadSystemAbilityCallback() == nullptr && waitedMs < TEST_LOAD_CALLBACK_WAIT_MS) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        ++waitedMs;
    }
    // Replay samgr's load-callback thread: publish the proxy, then notify.
    std::thread loader([this, &remote]() { client_->LoadSystemAbilitySuccess(remote); });
    caller.join();
    loader.join();
    // The caller reached the load path...
    EXPECT_NE(GetCapturedLoadSystemAbilityCallback(), nullptr);
    // ...and woke up with the proxy already published: no deadlock on
    // proxyMutex_ and no spurious nullptr (both would regress bug11's fix).
    EXPECT_NE(result, nullptr);
    ResetCapturedLoadSystemAbilityCallback();
    ResetMockSystemAbilityManager();
}

/**
 * @tc.name GetIObjectEditorManager_003
 * @tc.desc Test GetIObjectEditorManager races UnsubscribeSystemAbility without deadlock (bug12)
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, GetIObjectEditorManager_003, TestSize.Level1)
{
    InitMockSystemAbilityManager();
    client_->oeSAProxy_ = sptr<IObjectEditorManager>((IObjectEditorManager*)new MockObjectEditorManagerStub());
    std::atomic<int32_t> succeeded = 0;
    for (int32_t i = 0; i < TEST_LISTENER_RACE_ROUNDS; ++i) {
        std::thread caller([this, &succeeded]() {
            if (client_->GetIObjectEditorManager() != nullptr) {
                succeeded.fetch_add(1);
            }
        });
        std::thread unsubscriber([this]() { client_->UnsubscribeSystemAbility(); });
        caller.join();
        unsubscriber.join();
    }
    // The pre-set proxy keeps every call on the fast path, so each one must
    // return non-null; this exercises the production entry (hoisted
    // SubscribeSystemAbility under listenerMutex_ + proxyMutex_ fast check)
    // against the unsubscribe path and hangs on any lock-order regression.
    EXPECT_EQ(succeeded.load(), TEST_LISTENER_RACE_ROUNDS);
    ResetMockSystemAbilityManager();
}

/**
 * @tc.name StartObjectEditorExtension_001
 * @tc.desc Test StartObjectEditorExtension method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, StartObjectEditorExtension_001, TestSize.Level1)
{
    const sptr<IObjectEditorClientCallback> objectEditorCallback =
        sptr<MockObjectEditorClientCallback>::MakeSptr();
    std::unique_ptr<ObjectEditorDocument> document = std::make_unique<ObjectEditorDocument>();
    sptr<IObjectEditorService> oeExtensionRemoteObject = nullptr;
    bool isPackageExtension = false;
    ErrCode ret = client_->StartObjectEditorExtension(
        document, objectEditorCallback, oeExtensionRemoteObject, isPackageExtension);
    EXPECT_EQ(ret, ObjectEditorClientErrCode::CLIENT_UNKNOWN_OPERATE);
}

/**
 * @tc.name StartObjectEditorExtension_002
 * @tc.desc Test StartObjectEditorExtension method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, StartObjectEditorExtension_002, TestSize.Level1)
{
    const sptr<IObjectEditorClientCallback> objectEditorCallback =
        sptr<MockObjectEditorClientCallback>::MakeSptr();
    std::unique_ptr<ObjectEditorDocument> document = std::make_unique<ObjectEditorDocument>();
    sptr<IObjectEditorService> oeExtensionRemoteObject = nullptr;
    bool isPackageExtension = false;
    Stub stub;
    stub.set(ADDR(&ObjectEditorClient::GetIObjectEditorManager), GetIObjectEditorManager_stub);
    stub.set(ADDR(&ObjectEditorClient::PrepareFiles), MockPrepareFiles);
    ErrCode ret = client_->StartObjectEditorExtension(
        document, objectEditorCallback, oeExtensionRemoteObject, isPackageExtension);
    EXPECT_EQ(ret, ObjectEditorClientErrCode::CLIENT_UNKNOWN_OPERATE);
}

/**
 * @tc.name StartObjectEditorExtension_003
 * @tc.desc Test StartObjectEditorExtension method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, StartObjectEditorExtension_003, TestSize.Level1)
{
    const sptr<IObjectEditorClientCallback> objectEditorCallback =
        sptr<MockObjectEditorClientCallback>::MakeSptr();
    std::unique_ptr<ObjectEditorDocument> document = std::make_unique<ObjectEditorDocument>();
    document->SetOperateType(OperateType::CREATE_BY_FILE);
    sptr<IObjectEditorService> oeExtensionRemoteObject = nullptr;
    bool isPackageExtension = false;
    Stub stub;
    stub.set(ADDR(&ObjectEditorClient::GetIObjectEditorManager), GetIObjectEditorManager_stub);
    stub.set(ADDR(&ObjectEditorClient::PrepareFiles), MockPrepareFiles);
    ErrCode ret = client_->StartObjectEditorExtension(
        document, objectEditorCallback, oeExtensionRemoteObject, isPackageExtension);
    EXPECT_EQ(ret, ERR_INVALID_VALUE);
}

/**
 * @tc.name StartObjectEditorExtension_004
 * @tc.desc Test StartObjectEditorExtension method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, StartObjectEditorExtension_004, TestSize.Level1)
{
    const sptr<IObjectEditorClientCallback> objectEditorCallback =
        sptr<MockObjectEditorClientCallback>::MakeSptr();
    std::unique_ptr<ObjectEditorDocument> document = std::make_unique<ObjectEditorDocument>();
    document->SetOperateType(OperateType::CREATE_BY_FILE);
    sptr<IObjectEditorService> oeExtensionRemoteObject = nullptr;
    bool isPackageExtension = false;
    Stub stub;
    stub.set(ADDR(&ObjectEditorClient::PrepareFiles), MockPrepareFiles);
    stub.set(ADDR(&ObjectEditorClient::GetIObjectEditorManager), GetIObjectEditorManager_stub);
    ErrCode ret = client_->StartObjectEditorExtension(
        document, objectEditorCallback, oeExtensionRemoteObject, isPackageExtension);
    EXPECT_EQ(ret, ERR_INVALID_VALUE);
}

/**
 * @tc.name StartObjectEditorExtension_005
 * @tc.desc Test StartObjectEditorExtension method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, StartObjectEditorExtension_005, TestSize.Level1)
{
    const sptr<IObjectEditorClientCallback> objectEditorCallback =
        sptr<MockObjectEditorClientCallback>::MakeSptr();
    std::unique_ptr<ObjectEditorDocument> document = std::make_unique<ObjectEditorDocument>();
    document->SetOperateType(OperateType::CREATE_BY_FILE);
    sptr<IObjectEditorService> oeExtensionRemoteObject = nullptr;
    bool isPackageExtension = false;
    Stub stub;
    stub.set(ADDR(&ObjectEditorClient::PrepareFiles), MockPrepareFiles);
    stub.set(ADDR(&ObjectEditorClient::GetIObjectEditorManager), MockGetIObjectEditorManager);
    MockObjectEditorManagerStub* saProxy = GetMockProxy();
    EXPECT_CALL(*saProxy, StartObjectEditorExtension(_, _, _, _))
        .WillOnce(Return(ObjectEditorManagerErrCode::SA_INVALID_PARAMETER));
    ErrCode ret = client_->StartObjectEditorExtension(
        document, objectEditorCallback, oeExtensionRemoteObject, isPackageExtension);
    EXPECT_EQ(ret, ObjectEditorManagerErrCode::SA_INVALID_PARAMETER);
}

/**
 * @tc.name StartObjectEditorExtension_006
 * @tc.desc Test StartObjectEditorExtension method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, StartObjectEditorExtension_006, TestSize.Level1)
{
    const sptr<IObjectEditorClientCallback> objectEditorCallback =
        sptr<MockObjectEditorClientCallback>::MakeSptr();
    std::unique_ptr<ObjectEditorDocument> document = std::make_unique<ObjectEditorDocument>();
    document->SetOperateType(OperateType::CREATE_BY_FILE);
    sptr<IObjectEditorService> oeExtensionRemoteObject = nullptr;
    bool isPackageExtension = false;
    Stub stub;
    stub.set(ADDR(&ObjectEditorClient::PrepareFiles), MockPrepareFiles);
    stub.set(ADDR(&ObjectEditorClient::GetIObjectEditorManager), GetIObjectEditorManager_stub);
    ErrCode ret = client_->StartObjectEditorExtension(
        document, objectEditorCallback, oeExtensionRemoteObject, isPackageExtension);
    EXPECT_EQ(ret, ERR_INVALID_VALUE);
}

/**
 * @tc.name GenRandomUuid_001
 * @tc.desc Test GenRandomUuid method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, GenRandomUuid_001, TestSize.Level1)
{
    string ret = client_->GenRandomUuid();
    EXPECT_NE(ret, "");
}

/**
 * @tc.name GenRandomUuid_002
 * @tc.desc Test GenRandomUuid returns 36-char string with dashes at positions 8, 13, 18, 23
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, GenRandomUuid_002, TestSize.Level1)
{
    std::string ret = client_->GenRandomUuid();
    EXPECT_EQ(ret.size(), static_cast<size_t>(36));
    EXPECT_EQ(ret[8], '-');
    EXPECT_EQ(ret[13], '-');
    EXPECT_EQ(ret[18], '-');
    EXPECT_EQ(ret[23], '-');
}

/**
 * @tc.name GenRandomUuid_003
 * @tc.desc Test GenRandomUuid sets RFC 4122 version 4 nibble at position 14
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, GenRandomUuid_003, TestSize.Level1)
{
    for (int i = 0; i < 10; i++) {
        std::string ret = client_->GenRandomUuid();
        ASSERT_EQ(ret.size(), static_cast<size_t>(36));
        EXPECT_EQ(ret[14], '4') << "version nibble not '4' on iteration " << i;
    }
}

/**
 * @tc.name GenRandomUuid_004
 * @tc.desc Test GenRandomUuid sets RFC 4122 variant nibble at position 19 (8, 9, A, or B)
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, GenRandomUuid_004, TestSize.Level1)
{
    const std::string validVariants = "89AB";
    for (int i = 0; i < 10; i++) {
        std::string ret = client_->GenRandomUuid();
        ASSERT_EQ(ret.size(), static_cast<size_t>(36));
        EXPECT_NE(validVariants.find(ret[19]), std::string::npos)
            << "invalid variant nibble on iteration " << i << ": " << ret[19];
    }
}

/**
 * @tc.name GenRandomUuid_005
 * @tc.desc Test GenRandomUuid produces different values on consecutive calls
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, GenRandomUuid_005, TestSize.Level1)
{
    std::string ret1 = client_->GenRandomUuid();
    std::string ret2 = client_->GenRandomUuid();
    EXPECT_NE(ret1, ret2);
}

/**
 * @tc.name GenRandomUuid_006
 * @tc.desc Test GenRandomUuid uses only uppercase hex characters (0-9, A-F)
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, GenRandomUuid_006, TestSize.Level1)
{
    const std::string validHex = "0123456789ABCDEF";
    std::string ret = client_->GenRandomUuid();
    ASSERT_EQ(ret.size(), static_cast<size_t>(36));
    for (size_t i = 0; i < ret.size(); i++) {
        if (ret[i] == '-') {
            continue;
        }
        EXPECT_NE(validHex.find(ret[i]), std::string::npos)
            << "invalid hex char at position " << i << ": " << ret[i];
    }
}

/**
 * @tc.name StopObjectEditorExtension_001
 * @tc.desc Test StopObjectEditorExtension method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, StopObjectEditorExtension_001, TestSize.Level1)
{
    sptr<IObjectEditorService> oeExtensionRemoteObject = nullptr;
    bool isPackageExtension = false;
    Stub stub;
    stub.set(ADDR(&ObjectEditorClient::GetIObjectEditorManager), GetIObjectEditorManager_stub);
    std::unique_ptr<ObjectEditorDocument> document;
    ErrCode ret = client_->StopObjectEditorExtension(
        document, oeExtensionRemoteObject, isPackageExtension);
    EXPECT_EQ(ret, ERR_INVALID_VALUE);
}

/**
 * @tc.name StopObjectEditorExtension_002
 * @tc.desc Test StopObjectEditorExtension method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, StopObjectEditorExtension_002, TestSize.Level1)
{
    sptr<IObjectEditorService> oeExtensionRemoteObject = sptr<MockObjectEditorService>::MakeSptr();
    bool isPackageExtension = false;
    Stub stub;
    stub.set(ADDR(&ObjectEditorClient::GetIObjectEditorManager), MockGetIObjectEditorManager);
    std::unique_ptr<ObjectEditorDocument> document;
    ErrCode ret = client_->StopObjectEditorExtension(
        document, oeExtensionRemoteObject, isPackageExtension);
    EXPECT_EQ(ret, ERR_INVALID_VALUE);
}

/**
 * @tc.name GetIcon_001
 * @tc.desc Test GetIcon method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, GetIcon_001, TestSize.Level1)
{
    std::string hmid;
    std::string resFilePatch;
    Stub stub;
    stub.set(ADDR(&ObjectEditorClient::GetIObjectEditorManager), GetIObjectEditorManager_stub);
    ErrCode ret = client_->GetIcon(hmid, resFilePatch);
    EXPECT_EQ(ret, ERR_INVALID_VALUE);
}

/**
 * @tc.name GetIcon_002
 * @tc.desc Test GetIcon method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, GetIcon_002, TestSize.Level1)
{
    std::string hmid;
    std::string resFilePatch;
    Stub stub;
    stub.set(ADDR(&ObjectEditorClient::GetIObjectEditorManager), MockGetIObjectEditorManager);
    MockObjectEditorManagerStub* saProxy = GetMockProxy();
    EXPECT_CALL(*saProxy, GetIconByOEid(_, _))
        .WillOnce(Return(ObjectEditorManagerErrCode::SA_PERMISSION_DENIED));
    ErrCode ret = client_->GetIcon(hmid, resFilePatch);
    EXPECT_EQ(ret, ObjectEditorManagerErrCode::SA_PERMISSION_DENIED);
}

/**
 * @tc.name GetIcon_003
 * @tc.desc Test GetIcon method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, GetIcon_003, TestSize.Level1)
{
    std::string hmid;
    std::string resFilePatch;
    Stub stub;
    stub.set(ADDR(&ObjectEditorClient::GetIObjectEditorManager), MockGetIObjectEditorManager);
    MockObjectEditorManagerStub* saProxy = GetMockProxy();
    EXPECT_CALL(*saProxy, GetIconByOEid(_, _))
        .WillOnce(Return(ERR_OK));
    ErrCode ret = client_->GetIcon(hmid, resFilePatch);
    EXPECT_EQ(ret, ERR_OK);
}

/**
 * @tc.name GetFormatName_001
 * @tc.desc Test GetFormatName method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, GetFormatName_001, TestSize.Level1)
{
    std::string hmid;
    std::string locale;
    std::string formatName;
    Stub stub;
    stub.set(ADDR(&ObjectEditorClient::GetIObjectEditorManager), GetIObjectEditorManager_stub);
    ErrCode ret = client_->GetFormatName(hmid, locale, formatName);
    EXPECT_EQ(ret, ERR_INVALID_VALUE);
}

/**
 * @tc.name GetFormatName_002
 * @tc.desc Test GetFormatName method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, GetFormatName_002, TestSize.Level1)
{
    std::string hmid;
    std::string locale;
    std::string formatName;
    Stub stub;
    stub.set(ADDR(&ObjectEditorClient::GetIObjectEditorManager), MockGetIObjectEditorManager);
    MockObjectEditorManagerStub* saProxy = GetMockProxy();
    EXPECT_CALL(*saProxy, GetFormatName(_, _, _))
        .WillOnce(Return(ObjectEditorManagerErrCode::SA_PERMISSION_DENIED));
    ErrCode ret = client_->GetFormatName(hmid, locale, formatName);
    EXPECT_EQ(ret, ObjectEditorManagerErrCode::SA_PERMISSION_DENIED);
}

/**
 * @tc.name GetFormatName_003
 * @tc.desc Test GetFormatName method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, GetFormatName_003, TestSize.Level1)
{
    std::string hmid;
    std::string locale;
    std::string formatName;
    Stub stub;
    stub.set(ADDR(&ObjectEditorClient::GetIObjectEditorManager), MockGetIObjectEditorManager);
    MockObjectEditorManagerStub* saProxy = GetMockProxy();
    EXPECT_CALL(*saProxy, GetFormatName(_, _, _))
        .WillOnce(Return(ERR_OK));
    ErrCode ret = client_->GetFormatName(hmid, locale, formatName);
    EXPECT_EQ(ret, ERR_OK);
}

/**
 * @tc.name GetObjectEditorFormatByOEidAndLocale_001
 * @tc.desc Test GetObjectEditorFormatByOEidAndLocale method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, GetObjectEditorFormatByOEidAndLocale_001, TestSize.Level1)
{
    std::string hmid;
    std::string locale;
    std::unique_ptr<ObjectEditorFormat> format = std::make_unique<ObjectEditorFormat>();
    Stub stub;
    stub.set(ADDR(&ObjectEditorClient::GetIObjectEditorManager), GetIObjectEditorManager_stub);
    ErrCode ret = client_->GetObjectEditorFormatByOEidAndLocale(hmid, locale, format);
    EXPECT_EQ(ret, ERR_INVALID_VALUE);
}

/**
 * @tc.name GetObjectEditorFormatByOEidAndLocale_002
 * @tc.desc Test GetObjectEditorFormatByOEidAndLocale method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, GetObjectEditorFormatByOEidAndLocale_002, TestSize.Level1)
{
    std::string hmid;
    std::string locale;
    std::unique_ptr<ObjectEditorFormat> format = std::make_unique<ObjectEditorFormat>();
    Stub stub;
    stub.set(ADDR(&ObjectEditorClient::GetIObjectEditorManager), MockGetIObjectEditorManager);
    MockObjectEditorManagerStub* saProxy = GetMockProxy();
    EXPECT_CALL(*saProxy, GetObjectEditorFormatByOEidAndLocale(_, _, _))
        .WillOnce(Return(ObjectEditorManagerErrCode::SA_PERMISSION_DENIED));
    ErrCode ret = client_->GetObjectEditorFormatByOEidAndLocale(hmid, locale, format);
    EXPECT_EQ(ret, ObjectEditorManagerErrCode::SA_PERMISSION_DENIED);
}

/**
 * @tc.name GetObjectEditorFormatByOEidAndLocale_003
 * @tc.desc Test GetObjectEditorFormatByOEidAndLocale method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, GetObjectEditorFormatByOEidAndLocale_003, TestSize.Level1)
{
    std::string hmid;
    std::string locale;
    std::unique_ptr<ObjectEditorFormat> format = std::make_unique<ObjectEditorFormat>();
    Stub stub;
    stub.set(ADDR(&ObjectEditorClient::GetIObjectEditorManager), MockGetIObjectEditorManager);
    MockObjectEditorManagerStub* saProxy = GetMockProxy();
    EXPECT_CALL(*saProxy, GetObjectEditorFormatByOEidAndLocale(_, _, _))
        .WillOnce(Return(ERR_OK));
    ErrCode ret = client_->GetObjectEditorFormatByOEidAndLocale(hmid, locale, format);
    EXPECT_EQ(ret, ERR_OK);
}

/**
 * @tc.name GetObjectEditorFormatsByLocale_001
 * @tc.desc Test GetObjectEditorFormatsByLocale method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, GetObjectEditorFormatsByLocale_001, TestSize.Level1)
{
    std::string locale;
    std::vector<std::unique_ptr<ObjectEditorFormat>> formats;
    formats.push_back(std::make_unique<ObjectEditorFormat>());
    formats.push_back(std::make_unique<ObjectEditorFormat>());
    Stub stub;
    stub.set(ADDR(&ObjectEditorClient::GetIObjectEditorManager), GetIObjectEditorManager_stub);
    ErrCode ret = client_->GetObjectEditorFormatsByLocale(locale, formats);
    EXPECT_EQ(ret, ERR_INVALID_VALUE);
}

/**
 * @tc.name GetObjectEditorFormatsByLocale_002
 * @tc.desc Test GetObjectEditorFormatsByLocale method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, GetObjectEditorFormatsByLocale_002, TestSize.Level1)
{
    std::string locale;
    std::vector<std::unique_ptr<ObjectEditorFormat>> formats;
    formats.push_back(std::make_unique<ObjectEditorFormat>());
    formats.push_back(std::make_unique<ObjectEditorFormat>());
    Stub stub;
    stub.set(ADDR(&ObjectEditorClient::GetIObjectEditorManager), MockGetIObjectEditorManager);
    MockObjectEditorManagerStub* saProxy = GetMockProxy();
    EXPECT_CALL(*saProxy, GetObjectEditorFormatsByLocale(_, _))
        .WillOnce(Return(ObjectEditorManagerErrCode::SA_PERMISSION_DENIED));
    ErrCode ret = client_->GetObjectEditorFormatsByLocale(locale, formats);
    EXPECT_EQ(ret, ObjectEditorManagerErrCode::SA_PERMISSION_DENIED);
}

/**
 * @tc.name GetObjectEditorFormatsByLocale_003
 * @tc.desc Test GetObjectEditorFormatsByLocale method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, GetObjectEditorFormatsByLocale_003, TestSize.Level1)
{
    std::string locale;
    std::vector<std::unique_ptr<ObjectEditorFormat>> formats;
    formats.push_back(std::make_unique<ObjectEditorFormat>());
    formats.push_back(std::make_unique<ObjectEditorFormat>());
    Stub stub;
    stub.set(ADDR(&ObjectEditorClient::GetIObjectEditorManager), MockGetIObjectEditorManager);
    MockObjectEditorManagerStub* saProxy = GetMockProxy();
    EXPECT_CALL(*saProxy, GetObjectEditorFormatsByLocale(_, _))
        .WillOnce(Return(ERR_OK));
    ErrCode ret = client_->GetObjectEditorFormatsByLocale(locale, formats);
    EXPECT_EQ(ret, ERR_OK);
}

/**
 * @tc.name PrepareFiles_001
 * @tc.desc Test PrepareFiles method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, PrepareFiles_001, TestSize.Level1)
{
    std::unique_ptr<ObjectEditorDocument> document = std::make_unique<ObjectEditorDocument>();
    ErrCode ret = client_->PrepareFiles(document);
    EXPECT_EQ(ret, ObjectEditorClientErrCode::CLIENT_GET_PATH_ERROR);
}

/**
 * @tc.name PrepareFiles_002
 * @tc.desc Test PrepareFiles method
 * @tc.type FUNC
 */
HWTEST_F(ObjectEditorClientTest, PrepareFiles_002, TestSize.Level1)
{
    std::unique_ptr<ObjectEditorDocument> document = std::make_unique<ObjectEditorDocument>();
    ErrCode ret = client_->PrepareFiles(document);
    EXPECT_EQ(ret, ObjectEditorClientErrCode::CLIENT_GET_PATH_ERROR);
}

}
}
}
