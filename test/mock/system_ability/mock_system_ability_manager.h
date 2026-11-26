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

#ifndef MOCK_SYSTEM_ABILITY_MANAGER_H
#define MOCK_SYSTEM_ABILITY_MANAGER_H

#include "iremote_object.h"
#include "if_system_ability_manager.h"

namespace OHOS {

void SetMockSaMgrNull(bool isNull);
void SetMockBundleMgrRemoteNull(bool isNull);
void SetMockBundleMgrRemoteObj(const sptr<IRemoteObject> &obj);
void InitMockSystemAbilityManager();
void ResetMockSystemAbilityManager();

// Capture knob for async-load tests: StubSystemAbilityManager::LoadSystemAbility
// stores the callback it receives here instead of dropping it, so a test can
// trigger the load success/fail notification once the client has actually
// entered the load path.
sptr<ISystemAbilityLoadCallback> GetCapturedLoadSystemAbilityCallback();
void ResetCapturedLoadSystemAbilityCallback();

} // namespace OHOS

#endif // MOCK_SYSTEM_ABILITY_MANAGER_H