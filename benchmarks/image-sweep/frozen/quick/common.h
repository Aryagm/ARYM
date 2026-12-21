#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <zlib.h>
#include <cstring>
#include <memory>
using namespace std;
using Byte=uint8_t; using Bytes=vector<Byte>; using U=uint32_t; using L=uint64_t;
static void put(Bytes &b,U x){for(int i=0;i<4;i++)b.push_back(Byte(x>>(8*i)));}
static U get(const Bytes &b,int o){U x=0;for(int i=0;i<4;i++)x|=U(b.at(o+i))<<(8*i);return x;}
static U check(const Bytes &b){return crc32(0,b.data(),b.size());}
