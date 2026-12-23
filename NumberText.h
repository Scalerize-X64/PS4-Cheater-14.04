#pragma once

namespace PS4_Cheater
{
    using namespace System;
    using namespace System::Globalization;

    // The one place that reads and writes numbers typed or shown in the UI.
    // Rules: hexadecimal is always shown with "0x"; a leading "-" is accepted for
    // signed integers, Float, Double and pointer offsets.
    public ref class NumberText abstract sealed
    {
    public:
        // Trims, and turns a pasted Unicode minus sign into "-"
        static String^ Clean(String^ text)
        {
            return text == nullptr ? "" : text->Trim()->Replace((wchar_t)0x2212, L'-');
        }

        static bool HasHexPrefix(String^ text)
        {
            String^ s = Clean(text)->TrimStart(L'-', L'+');
            return s->StartsWith("0x", StringComparison::OrdinalIgnoreCase);
        }

        static UInt64 ParseUnsigned(String^ text, bool hexMode, UInt64 max)
        {
            bool negative, hex;
            String^ body = Split(text, hexMode, negative, hex);
            if (negative)
                throw gcnew FormatException("This type is unsigned. Choose a Signed type to use \"-\".");
            UInt64 value = Magnitude(body, hex, text);
            if (value > max) throw OutOfRange(text);
            return value;
        }

        // In hex, a positive value may also be the raw two's complement pattern (0xFFFFFF9C)
        static Int64 ParseSigned(String^ text, bool hexMode, int bits)
        {
            bool negative, hex;
            String^ body = Split(text, hexMode, negative, hex);
            UInt64 value = Magnitude(body, hex, text);
            UInt64 half = 1ULL << (bits - 1);
            UInt64 full = bits == 64 ? UInt64::MaxValue : (1ULL << bits) - 1;

            if (negative)
            {
                if (value > half) throw OutOfRange(text);
                return (Int64)(0ULL - value);
            }
            if (value > (hex ? full : half - 1)) throw OutOfRange(text);
            if (bits < 64 && value >= half) return (Int64)value - (Int64)(1ULL << bits);
            return (Int64)value;
        }

        // In hex, the digits are the IEEE bit pattern; "-" flips the sign
        static array<Byte>^ ParseSingle(String^ text, bool hexMode)
        {
            bool negative, hex;
            String^ body = Split(text, hexMode, negative, hex);
            if (hex)
            {
                UInt64 bits = Magnitude(body, true, text);
                if (bits > UInt32::MaxValue) throw OutOfRange(text);
                if (negative) bits ^= 0x80000000ULL;
                return BitConverter::GetBytes((UInt32)bits);
            }
            String^ sign = negative ? "-" : "";
            return BitConverter::GetBytes(Single::Parse(sign + body->Replace(L',', L'.'),
                NumberStyles::Float, CultureInfo::InvariantCulture));
        }

        static array<Byte>^ ParseDouble(String^ text, bool hexMode)
        {
            bool negative, hex;
            String^ body = Split(text, hexMode, negative, hex);
            if (hex)
            {
                UInt64 bits = Magnitude(body, true, text);
                if (negative) bits ^= 0x8000000000000000ULL;
                return BitConverter::GetBytes(bits);
            }
            String^ sign = negative ? "-" : "";
            return BitConverter::GetBytes(Double::Parse(sign + body->Replace(L',', L'.'),
                NumberStyles::Float, CultureInfo::InvariantCulture));
        }

        // Accepts "0x1F", "1F" and the "p->0x1F" shown for pointer cheats
        static UInt64 ParseAddress(String^ text)
        {
            String^ s = Clean(text);
            if (s->StartsWith("p->")) s = s->Substring(3);
            return ParseUnsigned(s, true, UInt64::MaxValue);
        }

        static Int64 ParseOffset(String^ text) { return ParseSigned(text, true, 64); }

        // Byte strings: "0x0102AB", "01 02 AB", "0x01,0x02" and "0102ab" are all accepted
        static array<Byte>^ ParseBytes(String^ text)
        {
            if (text == nullptr) throw gcnew ArgumentNullException("text");
            System::Text::StringBuilder^ digits = gcnew System::Text::StringBuilder();
            array<wchar_t>^ separators = { L' ', L',', L'\t', L'\r', L'\n' };
            for each (String^ part in text->Split(separators, StringSplitOptions::RemoveEmptyEntries))
            {
                String^ token = part;
                if (token->StartsWith("0x", StringComparison::OrdinalIgnoreCase)) token = token->Substring(2);
                if (token->Length == 1) token = "0" + token;
                if (token->Length == 0 || (token->Length & 1) != 0)
                    throw gcnew FormatException("Enter hex bytes as pairs of digits, for example 0x90 0x90.");
                digits->Append(token);
            }
            String^ all = digits->ToString();
            array<Byte>^ bytes = gcnew array<Byte>(all->Length / 2);
            for (int i = 0; i < bytes->Length; ++i)
            {
                Byte value;
                if (!Byte::TryParse(all->Substring(i * 2, 2), NumberStyles::AllowHexSpecifier,
                    CultureInfo::InvariantCulture, value))
                    throw gcnew FormatException("\"" + text + "\" contains characters that are not hexadecimal.");
                bytes[i] = value;
            }
            return bytes;
        }

        static String^ Bytes(array<Byte>^ bytes) { return "0x" + BitConverter::ToString(bytes)->Replace("-", ""); }
        static String^ Address(UInt64 value) { return "0x" + value.ToString("X"); }

        // format is "X", "X2", "X8" ...
        static String^ Signed(Int64 value, String^ format)
        {
            if (value >= 0) return "0x" + value.ToString(format);
            UInt64 magnitude = 0ULL - (UInt64)value;
            return "-0x" + magnitude.ToString(format);
        }

    private:
        static String^ Split(String^ text, bool hexMode, bool% negative, bool% hex)
        {
            String^ s = Clean(text);
            negative = s->StartsWith("-");
            if (negative || s->StartsWith("+")) s = s->Substring(1);
            hex = hexMode;
            if (s->StartsWith("0x", StringComparison::OrdinalIgnoreCase))
            {
                hex = true;
                s = s->Substring(2);
            }
            if (s->Length == 0 || s->StartsWith("-") || s->StartsWith("+"))
                throw gcnew FormatException("Enter a number.");
            return s;
        }

        static UInt64 Magnitude(String^ body, bool hex, String^ original)
        {
            UInt64 value;
            if (!UInt64::TryParse(body, hex ? NumberStyles::AllowHexSpecifier : NumberStyles::None,
                CultureInfo::InvariantCulture, value))
            {
                String^ kind = hex ? "hex number." : "number.";
                throw gcnew FormatException("\"" + original + "\" is not a valid " + kind);
            }
            return value;
        }

        static Exception^ OutOfRange(String^ text)
        {
            return gcnew OverflowException("\"" + text + "\" is out of range for this type.");
        }
    };
}
