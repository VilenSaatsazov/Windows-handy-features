// Identifiers shared by the property handler, its registration and the tests.
#pragma once
#include <windows.h>
#include <propsys.h>

#define HANDLER_CLSID_TEXT L"{5E0C9A37-2D4B-4F86-8B1A-7F60C2D9E315}"
constexpr CLSID kHandlerClsid = {
    0x5E0C9A37, 0x2D4B, 0x4F86, {0x8B, 0x1A, 0x7F, 0x60, 0xC2, 0xD9, 0xE3, 0x15}};

// Must match columns.propdesc.
constexpr wchar_t kReversedByBlockName[] = L"PatternRename.SortColumns.NameReversedByBlock";
constexpr PROPERTYKEY kReversedByBlock = {
    {0xB87D2F8E, 0x64C1, 0x4B0B, {0x9A, 0x52, 0x3C, 0x7E, 0x19, 0xD0, 0xA6, 0xF4}}, 100};
