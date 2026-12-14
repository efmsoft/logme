#include <stddef.h>
#include <string.h>

#include <Logme/Utils.h>

#include "IntJeaiii.h"

#if defined(_MSC_VER)
#define LOGME_NOINLINE __declspec(noinline)
#else
#define LOGME_NOINLINE __attribute__((noinline))
#endif

namespace
{
  // Kept out of line: with MSVC /GS, its local array would add a stack
  // cookie check to every call of PrintIntJeaiii.
  LOGME_NOINLINE int PrintIntToSmallBuffer(
    char* buffer
    , size_t size
    , int value
  )
  {
    char temp[Logme::Jeaiii::MAX_INT_LENGTH + 1];
    const size_t len = (size_t)(Logme::Jeaiii::FormatInt32(temp, value) - temp);
    if (len >= size)
      return -1;

    memcpy(buffer, temp, len);
    buffer[len] = 0;
    return (int)len;
  }
}

int Logme::PrintIntJeaiii(
  char* buffer
  , size_t size
  , int value
)
{
  if (buffer != nullptr && size > Jeaiii::MAX_INT_LENGTH)
  {
    char* end = Jeaiii::FormatInt32(buffer, value);
    *end = 0;
    return (int)(end - buffer);
  }

  if (buffer == nullptr)
    return -1;

  return PrintIntToSmallBuffer(buffer, size, value);
}
