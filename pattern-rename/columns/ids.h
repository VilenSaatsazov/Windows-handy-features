// Identifiers shared by the property handler, its registration and the tests.
#pragma once
#include <windows.h>
#include <propsys.h>

#include <iterator>
#include <string>

#include "blocks.h"

// Supplies the columns for file types that have no property handler.
#define HANDLER_CLSID_TEXT L"{5E0C9A37-2D4B-4F86-8B1A-7F60C2D9E315}"
constexpr CLSID kHandlerClsid = {
    0x5E0C9A37, 0x2D4B, 0x4F86, {0x8B, 0x1A, 0x7F, 0x60, 0xC2, 0xD9, 0xE3, 0x15}};

// Adds the columns to the image properties that the handler of Windows supplies.
#define IMAGE_CLSID_TEXT L"{C3A1F7D2-90BE-4E57-A6D4-18F2B35C7E60}"
constexpr CLSID kImageClsid = {
    0xC3A1F7D2, 0x90BE, 0x4E57, {0xA6, 0xD4, 0x18, 0xF2, 0xB3, 0x5C, 0x7E, 0x60}};

// The image property handler of Windows.
#define WINDOWS_IMAGE_CLSID_TEXT L"{A38B883C-1682-497E-97B0-0A3A9E801682}"
constexpr CLSID kWindowsImageClsid = {
    0xA38B883C, 0x1682, 0x497E, {0x97, 0xB0, 0x0A, 0x3A, 0x9E, 0x80, 0x16, 0x82}};

// The columns; must match columns.propdesc.
constexpr GUID kColumnFormat = {0xB87D2F8E, 0x64C1, 0x4B0B, {0x9A, 0x52, 0x3C, 0x7E, 0x19, 0xD0, 0xA6, 0xF4}};
struct Column {
    DWORD id;
    const wchar_t* name;
    const wchar_t* label;
    std::wstring (*text)(const std::wstring& fileName);
};
constexpr Column kColumns[] = {
    {101, L"PatternRename.SortColumns.NameReversed", L"Name reversed", ReversedName},
    {102, L"PatternRename.SortColumns.NameByBlock", L"Name by block", NameByBlock},
    {100, L"PatternRename.SortColumns.NameReversedByBlock", L"Name reversed by block", ReversedBlocks},
};
