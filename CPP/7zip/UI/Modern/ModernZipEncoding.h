// ZIP encoding heuristics and the per-file code page preference.
#ifndef ZIP7_INC_MODERN_ZIP_ENCODING_H
#define ZIP7_INC_MODERN_ZIP_ENCODING_H

#include <vector>

#include "../../../Windows/PropVariant.h"
#include "../../Archive/IArchive.h"
#include "../../Archive/Zip/ZipLegacyName.h"
#include "ModernJson.h"

namespace NModernApp {

struct CZipEncoding
{
  UString Detected;
  unsigned Confidence;
  bool ShowBanner;

  CZipEncoding(): Confidence(0), ShowBanner(false) {}

  static unsigned Score(UINT cp, const wchar_t *text, int len)
  {
    static const wchar_t simplified[] =
        L"\u6863\u56fe\u8d44\u6599\u538b\u7f29\u4e66\u7f51\u9879\u5b9e\u9a8c\u6d4b\u8bd5\u9ad8\u7ea7\u76ee\u5f55";
    static const wchar_t traditional[] =
        L"\u6a94\u5716\u8cc7\u6599\u58d3\u7e2e\u66f8\u7db2\u9805\u5be6\u9a57\u6e2c\u8a66\u9ad8\u7d1a\u76ee\u9304";
    unsigned score = 0;
    for (int i = 0; i < len; ++i)
    {
      const wchar_t c = text[i];
      if (c == 0 || c < 0x20 || (c >= 0xe000 && c <= 0xf8ff))
        continue;
      if (cp == 932 && c >= 0x3041 && c <= 0x30fa)
        score += 5;
      else if (c >= 0x4e00 && c <= 0x9fff)
      {
        score += 2;
        if ((cp == 936 && wcschr(simplified, c)) ||
            (cp == 950 && wcschr(traditional, c)))
          score += 3;
      }
    }
    return score;
  }

  void Detect(IInArchive *archive, UInt32 itemCount)
  {
    static const UINT pages[] = { CP_UTF8, 936, 932, 950 };
    unsigned scores[4] = {}, valid[4] = {}, sampled = 0;
    size_t sampledBytes = 0;
    for (UInt32 i = 0; i < itemCount && sampled < 64 && sampledBytes < 65536; ++i)
    {
      NWindows::NCOM::CPropVariant value;
      if (archive->GetProperty(i, NArchive::NZip::kpidLegacyNameBytes, &value) != S_OK ||
          value.vt != VT_BSTR || !value.bstrVal)
        continue;
      const char *name = (const char *)value.bstrVal;
      const UInt32 size = ::SysStringByteLen(value.bstrVal);
      UInt32 j = 0;
      while (j < size && (unsigned char)name[j] < 128) ++j;
      if (j == size)
        continue;
      ++sampled;
      sampledBytes += size;
      std::vector<wchar_t> decoded(size);
      for (unsigned k = 0; k < Z7_ARRAY_SIZE(pages); ++k)
      {
        const int len = ::MultiByteToWideChar(pages[k], MB_ERR_INVALID_CHARS,
            name, (int)size, decoded.data(), (int)decoded.size());
        if (len <= 0)
          continue;
        ++valid[k];
        scores[k] += Score(pages[k], decoded.data(), len);
      }
    }
    if (!sampled)
      return;
    ShowBanner = true;
    if (valid[0] == sampled)
    {
      Detected = L"UTF-8";
      Confidence = 99;
    }
    else
    {
      unsigned best = 0, second = 0, winner = 0;
      for (unsigned k = 1; k < Z7_ARRAY_SIZE(pages); ++k)
      {
        if (valid[k] != sampled)
          continue;
        const unsigned score = 1 + scores[k];
        if (score > best)
        {
          second = best;
          best = score;
          winner = k;
        }
        else if (score > second)
          second = score;
      }
      if (!winner)
        return;
      Detected = NModernJson::UInt64ToW(pages[winner]);
      const unsigned margin = best - second;
      Confidence = best >= 3 && (!second || (margin >= 3 && margin * 3 >= best))
          ? 90 : (margin ? 72 : 55);
    }
    ShowBanner = Confidence < 85;
  }

  void AppendJson(UString &json) const
  {
    json += L",\"detectedEncoding\":";
    NModernJson::AppendEscapedW(json, Detected);
    json += L",\"encodingConfidence\":";
    if (Confidence == 100)
      json += L"1.0";
    else
    {
      json += L"0.";
      if (Confidence < 10) json += L'0';
      json += NModernJson::UInt64ToW(Confidence);
    }
    json += ShowBanner ? L",\"showEncodingBanner\":true" : L",\"showEncodingBanner\":false";
  }
};

}
#endif
