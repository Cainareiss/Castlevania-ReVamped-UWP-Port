#include "runner_host.h"

#include <windows.h>

#include <array>
#include <cstring>

namespace cvr::wrapper
{
namespace
{

bool ReadAt(HANDLE file, std::uint64_t offset, void* buffer, DWORD bytes)
{
    LARGE_INTEGER position{};
    position.QuadPart = static_cast<LONGLONG>(offset);
    if (!SetFilePointerEx(file, position, nullptr, FILE_BEGIN)) return false;

    DWORD read = 0;
    return ReadFile(file, buffer, bytes, &read, nullptr) != FALSE && read == bytes;
}

bool IsChunk(char const* value, char const* expected)
{
    return value[0] == expected[0] && value[1] == expected[1] &&
           value[2] == expected[2] && value[3] == expected[3];
}

std::uint32_t ReadU32(std::array<char, 8> const& header)
{
    auto const* bytes = reinterpret_cast<unsigned char const*>(header.data() + 4);
    return static_cast<std::uint32_t>(bytes[0]) |
           (static_cast<std::uint32_t>(bytes[1]) << 8) |
           (static_cast<std::uint32_t>(bytes[2]) << 16) |
           (static_cast<std::uint32_t>(bytes[3]) << 24);
}

} // namespace

DataWinProbe ProbeDataWin(std::wstring const& path)
{
    DataWinProbe result;
    if (path.empty())
    {
        result.message = L"data.win path was not supplied";
        return result;
    }

    HANDLE file = CreateFile2(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              OPEN_EXISTING, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        result.message = L"data.win was not found";
        return result;
    }

    LARGE_INTEGER fileSize{};
    if (!GetFileSizeEx(file, &fileSize) || fileSize.QuadPart < 16)
    {
        CloseHandle(file);
        result.kind = DataWinKind::Invalid;
        result.message = L"data.win is too small to be a GameMaker container";
        return result;
    }
    result.size = static_cast<std::uint64_t>(fileSize.QuadPart);

    std::array<char, 8> form{};
    if (!ReadAt(file, 0, form.data(), static_cast<DWORD>(form.size())) ||
        std::memcmp(form.data(), "FORM", 4) != 0)
    {
        CloseHandle(file);
        result.kind = DataWinKind::Invalid;
        result.message = L"data.win does not start with a FORM container";
        return result;
    }

    bool structurallyValid = true;
    std::uint64_t offset = 8;
    while (offset + 8 <= result.size)
    {
        std::array<char, 8> header{};
        if (!ReadAt(file, offset, header.data(), static_cast<DWORD>(header.size())))
        {
            structurallyValid = false;
            break;
        }

        if (IsChunk(header.data(), "GEN8")) result.hasGen8 = true;
        if (IsChunk(header.data(), "CODE")) result.hasCode = true;
        if (IsChunk(header.data(), "FUNC")) result.hasFunc = true;
        if (IsChunk(header.data(), "VARI")) result.hasVari = true;

        std::uint32_t chunkSize = ReadU32(header);
        std::uint64_t next = offset + 8ull + chunkSize;
        if (next <= offset || next > result.size)
        {
            structurallyValid = false;
            break;
        }
        offset = next;
    }
    if (offset != result.size) structurallyValid = false;
    CloseHandle(file);

    if (!structurallyValid || !result.hasGen8)
    {
        result.kind = DataWinKind::Invalid;
        result.message = !structurallyValid
            ? L"GameMaker chunk table is truncated or malformed"
            : L"GameMaker GEN8 chunk was not found";
    }
    else if (result.hasCode && result.hasFunc && result.hasVari)
    {
        result.kind = DataWinKind::Bytecode;
        result.message = L"bytecode chunks detected; runner integration can continue";
    }
    else if (result.hasCode || result.hasFunc || result.hasVari)
    {
        result.kind = DataWinKind::Invalid;
        result.message = L"bytecode chunk set is incomplete (CODE/FUNC/VARI required)";
    }
    else
    {
        result.kind = DataWinKind::YycOrNative;
        result.message = L"no CODE/FUNC/VARI chunks detected; this is likely a YYC build";
    }
    return result;
}

std::wstring DataWinKindName(DataWinKind kind)
{
    switch (kind)
    {
    case DataWinKind::Missing: return L"missing";
    case DataWinKind::Invalid: return L"invalid";
    case DataWinKind::Bytecode: return L"bytecode";
    case DataWinKind::YycOrNative: return L"yyc-or-native";
    }
    return L"unknown";
}

} // namespace cvr::wrapper
