/*
 * ------------------------------------------------------------------------
 * 名称：file-association.cpp
 * 说明：登记 .nes 与 .enes 文件打开方式的实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-11-21
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "platform/shell/file-association.hpp"

#include <windows.h>
#include <shlobj.h>

#include <vector>

#include "platform/text/wide-text.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::win32::platform {

using ::ember::i18n::tr;
using ::ember::i18n::trf;
using ::ember::i18n::trNoop;

namespace {

/** 一种扩展名的登记信息：扩展名、类型标识与显示名称。 */
struct Association {
  std::wstring extension;
  std::wstring progId;
  const char* description;
};

const Association kAssociations[] = {
    {L".nes", L"Ember.Cartridge", trNoop("NES 卡带")},
    {L".enes", L"Ember.GamePackage", trNoop("Ember 游戏包")},
};

/** 读注册表里的一个字符串值（valueName 为空读默认值）；没有时为空。 */
std::wstring readString(HKEY root, const wchar_t* subKey, const wchar_t* valueName) {
  DWORD size = 0;
  if (RegGetValueW(root, subKey, valueName, RRF_RT_REG_SZ, nullptr, nullptr, &size) != ERROR_SUCCESS || size < sizeof(wchar_t)) return {};
  std::vector<wchar_t> buffer(size / sizeof(wchar_t) + 1, L'\0');
  if (RegGetValueW(root, subKey, valueName, RRF_RT_REG_SZ, nullptr, buffer.data(), &size) != ERROR_SUCCESS) return {};
  return std::wstring(buffer.data());
}

/** 当前用户下的一个键里写字符串值（valueName 为空写默认值）；值已经相同时不写。失败时给出错误码。 */
LONG writeString(const wchar_t* subKey, const wchar_t* valueName, const std::wstring& value, bool& changed) {
  if (readString(HKEY_CURRENT_USER, subKey, valueName) == value) return ERROR_SUCCESS;
  HKEY key = nullptr;
  LONG status = RegCreateKeyExW(HKEY_CURRENT_USER, subKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr);
  if (status != ERROR_SUCCESS) return status;
  status = RegSetValueExW(key, valueName, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()), static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
  RegCloseKey(key);
  if (status == ERROR_SUCCESS) changed = true;
  return status;
}

/** 在扩展名的 OpenWithProgids 里加上本程序的类型（空值，没有时才写）。 */
LONG addOpenWithProgId(const Association& association, bool& changed) {
  const std::wstring openWithKey = L"Software\\Classes\\" + association.extension + L"\\OpenWithProgids";
  HKEY key = nullptr;
  LONG status = RegCreateKeyExW(HKEY_CURRENT_USER, openWithKey.c_str(), 0, nullptr, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, nullptr, &key, nullptr);
  if (status != ERROR_SUCCESS) return status;
  if (RegQueryValueExW(key, association.progId.c_str(), nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
    status = RegSetValueExW(key, association.progId.c_str(), 0, REG_NONE, nullptr, 0);
    if (status == ERROR_SUCCESS) changed = true;
  }
  RegCloseKey(key);
  return status;
}

/** 登记一种扩展名；失败时给出错误码。 */
LONG registerOne(const Association& association, const std::wstring& executable, bool& changed) {
  const std::wstring progIdKey = L"Software\\Classes\\" + association.progId;
  LONG status = writeString(progIdKey.c_str(), nullptr, widen(tr(association.description)), changed);
  if (status == ERROR_SUCCESS) status = writeString((progIdKey + L"\\DefaultIcon").c_str(), nullptr, L"\"" + executable + L"\",0", changed);
  if (status == ERROR_SUCCESS) status = writeString((progIdKey + L"\\shell\\open\\command").c_str(), nullptr, L"\"" + executable + L"\" \"%1\"", changed);
  if (status == ERROR_SUCCESS) status = addOpenWithProgId(association, changed);
  // 扩展名还没有默认程序时才把本程序设为默认；别的程序或用户已经选定的，不去改
  if (status == ERROR_SUCCESS && readString(HKEY_CLASSES_ROOT, association.extension.c_str(), nullptr).empty()) {
    status = writeString((L"Software\\Classes\\" + association.extension).c_str(), nullptr, association.progId, changed);
  }
  return status;
}

}  // namespace

std::string registerCartridgeAssociation(const std::filesystem::path& executable) {
  if (executable.empty()) return tr("找不到程序自己的路径");
  const std::wstring path = executable.native();
  bool changed = false;
  for (const Association& association : kAssociations) {
    const LONG status = registerOne(association, path, changed);
    if (status != ERROR_SUCCESS) {
      return trf("登记 {extension} 文件的打开方式失败（错误码 {status}）", {{"extension", narrow(association.extension)}, {"status", status}});
    }
  }
  if (changed) SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
  return {};
}

}  // namespace ember::win32::platform
