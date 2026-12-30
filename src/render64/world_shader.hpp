#pragma once
#include <d3dcompiler.h>
HRESULT world_shader(const wchar_t* path,const char* entry,const char* profile,ID3DBlob** out,ID3DBlob** error);
