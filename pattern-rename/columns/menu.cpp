#include "menu.h"

#include <algorithm>
#include <functional>
#include <string>
#include <vector>

#include "ids.h"
#include "registry.h"

// Explorer builds the Sort menu from the column list of the folder type. The lists of the current
// user replace those of the computer as a whole, so the first change starts with a full copy.

namespace {

constexpr wchar_t kTypes[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FolderTypes";
constexpr wchar_t kColumnList[] = L"ColumnList";

// Applies `edit` to the column list of every view of every folder type.
LSTATUS EditLists(const std::function<void(std::wstring&)>& edit) {
    Key types;
    LSTATUS error = RegOpenKeyExW(HKEY_CURRENT_USER, kTypes, 0, KEY_READ, &types.h);
    if (error) return error;
    for (const auto& type : Names(types.h, false)) {
        Key views;
        const std::wstring path = type + L"\\TopViews";
        if (RegOpenKeyExW(types.h, path.c_str(), 0, KEY_READ, &views.h)) continue;
        for (const auto& name : Names(views.h, false)) {
            Key view;
            std::wstring before;
            if (RegOpenKeyExW(views.h, name.c_str(), 0, KEY_READ | KEY_SET_VALUE, &view.h) ||
                !ReadText(view.h, kColumnList, before))
                continue;
            std::wstring after = before;
            edit(after);
            if (after == before) continue;
            const LSTATUS failed = RegSetValueExW(view.h, kColumnList, 0, REG_SZ, (const BYTE*)after.c_str(),
                                                  (DWORD)((after.size() + 1) * sizeof(wchar_t)));
            if (failed) error = failed;
        }
    }
    return error;
}

// A hidden column ("1") is offered in the menu without being shown in the folder.
std::wstring ListEntry(const Column& column) { return std::wstring(L";1") + column.name; }

void RemoveColumns(std::wstring& list) {
    for (const Column& column : kColumns) {
        const std::wstring entry = ListEntry(column);
        for (size_t at = 0; (at = list.find(entry, at)) != std::wstring::npos;) {
            const size_t end = at + entry.size();
            // "NameReversed" is also the beginning of "NameReversedByBlock".
            if (end == list.size() || list[end] == L';') list.erase(at, entry.size());
            else at = end;
        }
    }
}

bool SameTree(HKEY a, HKEY b) {
    const auto values = Names(a, true), keys = Names(a, false);
    if (values != Names(b, true) || keys != Names(b, false)) return false;
    for (const auto& value : values) {
        DWORD typeA = 0, typeB = 0, sizeA = 0, sizeB = 0;
        if (RegQueryValueExW(a, value.c_str(), nullptr, &typeA, nullptr, &sizeA) ||
            RegQueryValueExW(b, value.c_str(), nullptr, &typeB, nullptr, &sizeB))
            return false;
        std::vector<BYTE> dataA(sizeA + 1), dataB(sizeB + 1);
        if (typeA != typeB || sizeA != sizeB ||
            RegQueryValueExW(a, value.c_str(), nullptr, nullptr, dataA.data(), &sizeA) ||
            RegQueryValueExW(b, value.c_str(), nullptr, nullptr, dataB.data(), &sizeB) || dataA != dataB)
            return false;
    }
    for (const auto& key : keys) {
        Key nextA, nextB;
        if (RegOpenKeyExW(a, key.c_str(), 0, KEY_READ, &nextA.h) ||
            RegOpenKeyExW(b, key.c_str(), 0, KEY_READ, &nextB.h) || !SameTree(nextA.h, nextB.h))
            return false;
    }
    return true;
}

// RegCopyTree is not used because it is refused for these keys; new keys get the rights of the user.
LSTATUS CopyTree(HKEY source, HKEY target) {
    for (const auto& name : Names(source, true)) {
        DWORD type = 0, size = 0;
        LSTATUS error = RegQueryValueExW(source, name.c_str(), nullptr, &type, nullptr, &size);
        std::vector<BYTE> data(size + 1);
        if (!error) error = RegQueryValueExW(source, name.c_str(), nullptr, &type, data.data(), &size);
        if (!error) error = RegSetValueExW(target, name.c_str(), 0, type, data.data(), size);
        if (error) return error;
    }
    for (const auto& name : Names(source, false)) {
        Key from, to;
        LSTATUS error = RegOpenKeyExW(source, name.c_str(), 0, KEY_READ, &from.h);
        if (!error)
            error = RegCreateKeyExW(target, name.c_str(), 0, nullptr, 0, KEY_READ | KEY_WRITE, nullptr, &to.h, nullptr);
        if (!error) error = CopyTree(from.h, to.h);
        if (error) return error;
    }
    return ERROR_SUCCESS;
}

}  // namespace

LSTATUS AddToSortMenu() {
    Key own;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kTypes, 0, KEY_READ, &own.h)) {
        Key source, target;
        LSTATUS error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, kTypes, 0, KEY_READ, &source.h);
        if (!error)
            error = RegCreateKeyExW(HKEY_CURRENT_USER, kTypes, 0, nullptr, 0, KEY_READ | KEY_WRITE, nullptr,
                                    &target.h, nullptr);
        if (!error) error = CopyTree(source.h, target.h);
        if (error) {
            // An incomplete copy would hide the folder types of the computer.
            RegDeleteTreeW(HKEY_CURRENT_USER, kTypes);
            return error;
        }
    }
    return EditLists([](std::wstring& list) {
        RemoveColumns(list);
        while (!list.empty() && list.back() == L';') list.pop_back();
        for (const Column& column : kColumns) list += ListEntry(column);
    });
}

LSTATUS RemoveFromSortMenu() {
    const LSTATUS error = EditLists(RemoveColumns);
    if (error) return error == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : error;
    bool unchanged = false;
    {
        Key user, computer;
        unchanged = !RegOpenKeyExW(HKEY_CURRENT_USER, kTypes, 0, KEY_READ, &user.h) &&
                    !RegOpenKeyExW(HKEY_LOCAL_MACHINE, kTypes, 0, KEY_READ, &computer.h) &&
                    SameTree(user.h, computer.h);
    }
    // Changes made by other programs are kept.
    return unchanged ? RegDeleteTreeW(HKEY_CURRENT_USER, kTypes) : ERROR_SUCCESS;
}
