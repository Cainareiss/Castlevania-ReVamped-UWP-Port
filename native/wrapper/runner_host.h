#pragma once

#include <cstdint>
#include <string>

namespace cvr::wrapper
{

enum class DataWinKind
{
    Missing,
    Invalid,
    Bytecode,
    YycOrNative,
};

struct DataWinProbe
{
    DataWinKind kind = DataWinKind::Missing;
    std::uint64_t size = 0;
    bool hasGen8 = false;
    bool hasCode = false;
    bool hasFunc = false;
    bool hasVari = false;
    std::wstring message;
};

// Reads only the container/chunk headers. It never modifies the file.
DataWinProbe ProbeDataWin(std::wstring const& path);

std::wstring DataWinKindName(DataWinKind kind);

} // namespace cvr::wrapper
