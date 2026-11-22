// util.h - string helpers
#pragma once
#include <string>
#include <vector>
#include <cstdint>

std::string toUtf8(const std::u32string& s);
std::u32string fromUtf8(const std::string& s, bool* valid = nullptr);
std::wstring toW(const std::u32string& s);
std::u32string fromW(const std::wstring& s);
std::string wToUtf8(const std::wstring& w);
std::wstring utf8ToW(const std::string& s);
std::u32string fromCodepage(const std::string& s, unsigned cp);  // 437, 1252
int uniToCp1252(char32_t c);  // -1 if not representable
std::wstring lowerW(std::wstring s);
std::wstring extOf(const std::wstring& path);   // lower-case, with dot
std::wstring fileNameOf(const std::wstring& path);
std::wstring dirOf(const std::wstring& path);
std::u32string U(const char* ascii);           // quick ASCII -> u32
std::u32string itou(long long v);
