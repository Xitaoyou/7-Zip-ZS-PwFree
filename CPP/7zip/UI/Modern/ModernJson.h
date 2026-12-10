// ModernJson.h - Lightweight zero-dependency UTF-8/UTF-16 JSON parser & builder (ASCII-safe)

#ifndef ZIP7_INC_MODERN_JSON_H
#define ZIP7_INC_MODERN_JSON_H

#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include "../../../Common/MyString.h"
#include "../../../Common/MyVector.h"
#include "../../../Common/UTFConvert.h"

namespace NModernJson {

enum EType
{
  kNull = 0,
  kBool,
  kNumber,
  kString,
  kArray,
  kObject
};

struct CVal;

struct CKV
{
  UString Key;
  CVal *Val;
  CKV(): Val(NULL) {}
};

struct CVal
{
  EType Type;
  bool BoolVal;
  double NumVal;
  Int64 IntVal;
  UString StrVal;
  CObjectVector<CVal> Arr;
  CObjectVector<CKV> Obj;

  CVal(): Type(kNull), BoolVal(false), NumVal(0.0), IntVal(0) {}
  ~CVal() { Clear(); }

  void Clear()
  {
    for (unsigned i = 0; i < Obj.Size(); i++)
      delete Obj[i].Val;
    Obj.Clear();
    Arr.Clear();
    StrVal.Empty();
    Type = kNull;
    BoolVal = false;
    NumVal = 0.0;
    IntVal = 0;
  }

  const CVal *Get(const wchar_t *key) const
  {
    if (Type != kObject)
      return NULL;
    for (unsigned i = 0; i < Obj.Size(); i++)
      if (Obj[i].Key == key)
        return Obj[i].Val;
    return NULL;
  }

  UString GetStr(const wchar_t *key, const wchar_t *def = L"") const
  {
    const CVal *v = Get(key);
    return (v && v->Type == kString) ? v->StrVal : UString(def);
  }

  bool GetBool(const wchar_t *key, bool def = false) const
  {
    const CVal *v = Get(key);
    return (v && v->Type == kBool) ? v->BoolVal : def;
  }

  Int64 GetInt(const wchar_t *key, Int64 def = 0) const
  {
    const CVal *v = Get(key);
    return (v && v->Type == kNumber) ? v->IntVal : def;
  }

private:
  CVal(const CVal &);
  CVal &operator=(const CVal &);
};

class CParser
{
  const wchar_t *_p;
  const wchar_t *_end;

  void SkipWs()
  {
    while (_p < _end)
    {
      const wchar_t c = *_p;
      if (c == L' ' || c == L'\t' || c == L'\r' || c == L'\n')
        _p++;
      else
        break;
    }
  }

  static int HexVal(wchar_t c)
  {
    if (c >= L'0' && c <= L'9') return c - L'0';
    if (c >= L'a' && c <= L'f') return 10 + (c - L'a');
    if (c >= L'A' && c <= L'F') return 10 + (c - L'A');
    return -1;
  }

  bool ParseString(UString &out)
  {
    out.Empty();
    if (_p >= _end || *_p != L'"')
      return false;
    _p++;
    while (_p < _end)
    {
      const wchar_t c = *_p++;
      if (c == L'"')
        return true;
      if (c == L'\\')
      {
        if (_p >= _end) return false;
        const wchar_t e = *_p++;
        switch (e)
        {
          case L'"':  out += L'"'; break;
          case L'\\': out += L'\\'; break;
          case L'/':  out += L'/'; break;
          case L'b':  out += L'\b'; break;
          case L'f':  out += L'\f'; break;
          case L'n':  out += L'\n'; break;
          case L'r':  out += L'\r'; break;
          case L't':  out += L'\t'; break;
          case L'u':
          {
            if (_end - _p < 4) return false;
            unsigned code = 0;
            for (int i = 0; i < 4; i++)
            {
              const int hv = HexVal(_p[i]);
              if (hv < 0) return false;
              code = (code << 4) | (unsigned)hv;
            }
            _p += 4;
            out += (wchar_t)code;
            break;
          }
          default: out += e; break;
        }
      }
      else
      {
        out += c;
      }
    }
    return false;
  }

  bool ParseNumber(CVal &out)
  {
    const wchar_t *start = _p;
    if (*_p == L'-') _p++;
    while (_p < _end && *_p >= L'0' && *_p <= L'9') _p++;
    bool isFloat = false;
    if (_p < _end && *_p == L'.')
    {
      isFloat = true;
      _p++;
      while (_p < _end && *_p >= L'0' && *_p <= L'9') _p++;
    }
    if (_p < _end && (*_p == L'e' || *_p == L'E'))
    {
      isFloat = true;
      _p++;
      if (_p < _end && (*_p == L'+' || *_p == L'-')) _p++;
      while (_p < _end && *_p >= L'0' && *_p <= L'9') _p++;
    }
    if (_p == start) return false;
    UString s;
    s.SetFrom(start, (unsigned)(_p - start));
    out.Type = kNumber;
    out.NumVal = wcstod(s, NULL);
    out.IntVal = isFloat ? (Int64)out.NumVal : _wtoi64(s);
    return true;
  }

public:
  bool Parse(const wchar_t *json, unsigned len, CVal &out)
  {
    _p = json;
    _end = json + len;
    if (!ParseValue(out, 0))
      return false;
    SkipWs();
    return _p == _end;
  }

private:
  bool ParseValue(CVal &out, unsigned depth)
  {
    if (depth > 64)
      return false;
    out.Clear();
    SkipWs();
    if (_p >= _end) return false;
    const wchar_t c = *_p;
    if (c == L'"')
    {
      out.Type = kString;
      return ParseString(out.StrVal);
    }
    if (c == L'{')
    {
      if (depth == 64) return false;
      _p++;
      out.Type = kObject;
      SkipWs();
      if (_p < _end && *_p == L'}') { _p++; return true; }
      while (_p < _end)
      {
        SkipWs();
        UString key;
        if (!ParseString(key)) return false;
        SkipWs();
        if (_p >= _end || *_p != L':') return false;
        _p++;
        CVal *val = new CVal();
        if (!ParseValue(*val, depth + 1)) { delete val; return false; }
        CKV &kv = out.Obj.AddNew();
        kv.Key = key;
        kv.Val = val;
        SkipWs();
        if (_p >= _end) return false;
        if (*_p == L'}') { _p++; return true; }
        if (*_p != L',') return false;
        _p++;
      }
      return false;
    }
    if (c == L'[')
    {
      if (depth == 64) return false;
      _p++;
      out.Type = kArray;
      SkipWs();
      if (_p < _end && *_p == L']') { _p++; return true; }
      while (_p < _end)
      {
        CVal &elem = out.Arr.AddNew();
        if (!ParseValue(elem, depth + 1)) return false;
        SkipWs();
        if (_p >= _end) return false;
        if (*_p == L']') { _p++; return true; }
        if (*_p != L',') return false;
        _p++;
      }
      return false;
    }
    if (c == L't' && _end - _p >= 4 && wcsncmp(_p, L"true", 4) == 0)
    {
      _p += 4;
      out.Type = kBool;
      out.BoolVal = true;
      return true;
    }
    if (c == L'f' && _end - _p >= 5 && wcsncmp(_p, L"false", 5) == 0)
    {
      _p += 5;
      out.Type = kBool;
      out.BoolVal = false;
      return true;
    }
    if (c == L'n' && _end - _p >= 4 && wcsncmp(_p, L"null", 4) == 0)
    {
      _p += 4;
      out.Type = kNull;
      return true;
    }
    return ParseNumber(out);
  }
};

inline void AppendEscapedW(UString &dst, const wchar_t *src)
{
  dst += L'"';
  if (src)
  {
    for (; *src; src++)
    {
      const wchar_t c = *src;
      switch (c)
      {
        case L'"':  dst += L"\\\""; break;
        case L'\\': dst += L"\\\\"; break;
        case L'\b': dst += L"\\b"; break;
        case L'\f': dst += L"\\f"; break;
        case L'\n': dst += L"\\n"; break;
        case L'\r': dst += L"\\r"; break;
        case L'\t': dst += L"\\t"; break;
        default:
          if ((unsigned)c < 0x20u)
          {
            wchar_t buf[8];
            swprintf_s(buf, 8, L"\\u%04x", (unsigned)c);
            dst += buf;
          }
          else
            dst += c;
          break;
      }
    }
  }
  dst += L'"';
}

inline UString Int64ToW(Int64 v)
{
  wchar_t buf[32];
  _i64tow_s(v, buf, 32, 10);
  return UString(buf);
}

inline UString UInt64ToW(UInt64 v)
{
  wchar_t buf[32];
  _ui64tow_s(v, buf, 32, 10);
  return UString(buf);
}

} // namespace NModernJson

#endif
