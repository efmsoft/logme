#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#if defined(_MSC_VER)
#define LOGME_JEAIII_INLINE __forceinline
#else
#define LOGME_JEAIII_INLINE inline __attribute__((always_inline))
#endif

// Integer to decimal text in the manner of James Edward Anhalt III (jeaiii).
//
// One multiplication turns u into the fixed-point value u / 10^e with 32
// fraction bits: the high half holds the leading one or two digits. Each
// next pair is the high half of (low half * 100). The digits come out left
// to right with no division and no loop, and the length is known from
// comparisons of u alone, before the multiplications finish.
//
// The constants were checked against std::to_chars for every 32-bit value.
namespace Logme
{
  namespace Jeaiii
  {
    // Sign and 10 digits, without the terminating null.
    constexpr size_t MAX_INT_LENGTH = 11;

    // 64-byte alignment keeps every 2-byte read within one cache line.
    alignas(64) inline constexpr char DIGITS[201] =
      "00010203040506070809"
      "10111213141516171819"
      "20212223242526272829"
      "30313233343536373839"
      "40414243444546474849"
      "50515253545556575859"
      "60616263646566676869"
      "70717273747576777879"
      "80818283848586878889"
      "90919293949596979899";

    LOGME_JEAIII_INLINE void WritePair(char* p, uint64_t pair)
    {
      memcpy(p, DIGITS + 2 * pair, 2);
    }

    // Writes the leading one or two digits of value (< 100). Two bytes are
    // always stored: after a single digit, the second byte is overwritten by
    // the following digits or by the terminating null.
    LOGME_JEAIII_INLINE char* WriteLead(char* p, uint64_t value, size_t single)
    {
      memcpy(p, DIGITS + 2 * value + single, 2);
      return p + 2 - single;
    }

    LOGME_JEAIII_INLINE uint64_t NextPair(uint64_t t)
    {
      return (uint64_t)(uint32_t)t * 100;
    }

    // Writes u without a terminating null and returns the end of the text.
    LOGME_JEAIII_INLINE char* FormatUInt32(char* p, uint32_t u)
    {
      if (u < 100)
        return WriteLead(p, u, u < 10);

      if (u < 1000000)
      {
        if (u < 10000)
        {
          // u / 10^2
          uint64_t t = (uint64_t)u * 42949673u;
          p = WriteLead(p, t >> 32, u < 1000);
          t = NextPair(t); WritePair(p, t >> 32);
          return p + 2;
        }

        // u / 10^4
        uint64_t t = (uint64_t)u * 429497u;
        p = WriteLead(p, t >> 32, u < 100000);
        t = NextPair(t); WritePair(p, t >> 32);
        t = NextPair(t); WritePair(p + 2, t >> 32);
        return p + 4;
      }

      if (u < 100000000)
      {
        // u / 10^6
        uint64_t t = ((uint64_t)u * 140737489u) >> 15;
        p = WriteLead(p, t >> 32, u < 10000000);
        t = NextPair(t); WritePair(p, t >> 32);
        t = NextPair(t); WritePair(p + 2, t >> 32);
        t = NextPair(t); WritePair(p + 4, t >> 32);
        return p + 6;
      }

      // u / 10^8; adding 1 makes up for the bits lost by the shift.
      uint64_t t = (((uint64_t)u * 1441151881u) >> 25) + 1;
      p = WriteLead(p, t >> 32, u < 1000000000);
      t = NextPair(t); WritePair(p, t >> 32);
      t = NextPair(t); WritePair(p + 2, t >> 32);
      t = NextPair(t); WritePair(p + 4, t >> 32);
      t = NextPair(t); WritePair(p + 6, t >> 32);
      return p + 8;
    }

    // Writes value without a terminating null and returns the end of the
    // text. p must have room for MAX_INT_LENGTH characters.
    LOGME_JEAIII_INLINE char* FormatInt32(char* p, int value)
    {
      uint32_t u = (uint32_t)value;
      if (value < 0)
      {
        *p++ = '-';
        u = 0u - u;
      }

      return FormatUInt32(p, u);
    }
  }
}
