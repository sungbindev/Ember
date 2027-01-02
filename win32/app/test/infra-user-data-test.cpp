/*
 * ------------------------------------------------------------------------
 * 名称：infra-user-data-test.cpp
 * 说明：用户数据位置适配的测试：state 如实给出启动时确定的目录、位置与是否被启动参数指定；directoryOf 按位置给出便携目录或应用数据目录。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-30
 * 备注：startMove 要启动新进程，不在单元环境里测。
 * ------------------------------------------------------------------------
 */

#include "infra/user-data/user-data-location-adapter.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <string>

namespace ember::win32 {
namespace {

TEST(InfraUserData, StateReportsResolvedDirectoryPlaceAndOverride) {
  platform::UserDataResolution resolution{std::filesystem::path("C:/app/ember-data"), shared::UserDataPlace::ExecutableDirectory};
  infra::UserDataLocationAdapter adapter(resolution, true, std::filesystem::path("C:/app/ember.exe"), std::filesystem::path("C:/users/x/AppData/Ember"));
  const auto state = adapter.state();
  EXPECT_EQ(state.directory, "C:/app/ember-data");
  EXPECT_EQ(state.place, shared::UserDataPlace::ExecutableDirectory);
  EXPECT_TRUE(state.overridden);
}

TEST(InfraUserData, DirectoryOfGivesPortableOrProfileDirectory) {
  platform::UserDataResolution resolution{std::filesystem::path("C:\\users\\x\\AppData\\Ember"), shared::UserDataPlace::UserProfile};
  infra::UserDataLocationAdapter adapter(resolution, false, std::filesystem::path("C:\\app\\ember.exe"), std::filesystem::path("C:\\users\\x\\AppData\\Ember"));
  // 软件所在目录旁是便携数据目录 ember-data
  EXPECT_EQ(adapter.directoryOf(shared::UserDataPlace::ExecutableDirectory), "C:\\app\\ember-data");
  // 应用数据目录就是给定的 profile 目录
  EXPECT_EQ(adapter.directoryOf(shared::UserDataPlace::UserProfile), "C:\\users\\x\\AppData\\Ember");
}

}  // namespace
}  // namespace ember::win32