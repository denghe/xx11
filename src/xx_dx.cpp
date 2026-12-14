#include "xx_dx.h"

#if XX_DX_VERSION == 11
#include "xx_dx11.cpp"
#else
#include "xx_dx12.cpp"
#endif
