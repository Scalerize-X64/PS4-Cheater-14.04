#pragma once
#include "NumberText.h"

namespace PS4_Cheater
{
    using namespace System;
    using namespace System::Collections::Generic;
    using namespace System::Globalization;
    using namespace System::Runtime::InteropServices;
    using namespace System::Windows::Forms;

    // Minimal binding to the Capstone disassembler (lib\capstone.dll, 5.x, BSD licence)
    ref class Capstone abstract sealed
    {
    private:
        literal int ARCH_X86 = 3;

        [DllImport("capstone.dll", CallingConvention = CallingConvention::Cdecl)]
        static int cs_open(int arch, int mode, IntPtr% handle);
        [DllImport("capstone.dll", CallingConvention = CallingConvention::Cdecl)]
        static int cs_close(IntPtr% handle);
        [DllImport("capstone.dll", CallingConvention = CallingConvention::Cdecl)]
        static IntPtr cs_disasm(IntPtr handle, array<Byte>^ code, IntPtr codeSize,
            UInt64 address, IntPtr count, IntPtr% instruction);
        [DllImport("capstone.dll", CallingConvention = CallingConvention::Cdecl)]
        static void cs_free(IntPtr instruction, IntPtr count);

    public:
        // Decodes the first instruction. bits is 16, 32 or 64.
        static String^ Decode(array<Byte>^ code, int bits, int% length)
        {
            return Decode(code, bits, length, 0);
        }

        static String^ Decode(array<Byte>^ code, int bits, int% length, UInt64 address)
        {
            length = 1;
            try
            {
                IntPtr handle = IntPtr::Zero;
                int mode = bits == 16 ? 2 : bits == 32 ? 4 : 8;
                if (cs_open(ARCH_X86, mode, handle) != 0) return "Invalid";
                try
                {
                    IntPtr instruction = IntPtr::Zero;
                    IntPtr count = cs_disasm(handle, code, IntPtr(code->Length), address, IntPtr(1), instruction);
                    if (count == IntPtr::Zero) return "Invalid";
                    try
                    {
                        // Field offsets of cs_insn in Capstone 5 on x64
                        length = (UInt16)Marshal::ReadInt16(instruction, 16);
                        String^ mnemonic = Marshal::PtrToStringAnsi(IntPtr::Add(instruction, 42));
                        String^ operands = Marshal::PtrToStringAnsi(IntPtr::Add(instruction, 74));
                        return (mnemonic + " " + operands)->Trim();
                    }
                    finally { cs_free(instruction, count); }
                }
                finally { cs_close(handle); }
            }
            catch (DllNotFoundException^) { return "capstone.dll not found"; }
            catch (BadImageFormatException^) { return "capstone.dll is not 64-bit"; }
        }
    };

    // HxD-style panel showing the bytes at the cursor as many data types
    public ref class DataInspector : Panel
    {
    private:
        DataGridView^ grid;
        RadioButton^ little_endian;
        RadioButton^ big_endian;
        CheckBox^ hex_basis;
        array<Byte>^ data;          // bytes from the cursor onwards, may be empty

        static array<String^>^ names = gcnew array<String^>
        {
            "Binary (8 bit)", "Int8", "UInt8", "Int16", "UInt16", "Int24", "UInt24", "Int32", "UInt32",
            "Int64", "UInt64", "LEB128", "ULEB128", "AnsiChar / char8_t", "WideChar / char16_t",
            "UTF-8 code point", "Single (float32)", "Double (float64)", "OLETIME", "FILETIME",
            "DOS date", "DOS time", "DOS time & date", "time_t (32 bit)", "time_t (64 bit)", "GUID",
            "Disassembly (x86-16)", "Disassembly (x86-32)", "Disassembly (x86-64)"
        };
        literal int FIRST_LINK_ROW = 1;    // Int8
        literal int LAST_LINK_ROW = 12;    // ULEB128

    public:
        // A "go to:" link was clicked; the argument is that row's value
        event Action<Decimal>^ GoToRequested;
        // Navigation arrows: 0 first, 1 previous, 2 next, 3 last; then the step in bytes
        event Action<int, int>^ NavigateRequested;

        DataInspector()
        {
            data = gcnew array<Byte>(0);

            grid = gcnew DataGridView();
            grid->Dock = DockStyle::Fill;
            grid->AllowUserToAddRows = false;
            grid->AllowUserToDeleteRows = false;
            grid->AllowUserToResizeRows = false;
            grid->RowHeadersVisible = false;
            grid->ColumnHeadersVisible = false;
            grid->ReadOnly = true;
            grid->MultiSelect = false;
            grid->SelectionMode = DataGridViewSelectionMode::FullRowSelect;
            grid->RowTemplate->Height = 20;
            DataGridViewTextBoxColumn^ nameColumn = gcnew DataGridViewTextBoxColumn();
            nameColumn->Width = 125;
            DataGridViewTextBoxColumn^ linkColumn = gcnew DataGridViewTextBoxColumn();
            linkColumn->Width = 45;
            DataGridViewTextBoxColumn^ valueColumn = gcnew DataGridViewTextBoxColumn();
            valueColumn->AutoSizeMode = DataGridViewAutoSizeColumnMode::Fill;
            grid->Columns->Add(nameColumn);
            grid->Columns->Add(linkColumn);
            grid->Columns->Add(valueColumn);
            for (int i = 0; i < names->Length; ++i)
            {
                grid->Rows->Add();
                grid->Rows[i]->Cells[0]->Value = names[i];
                if (i >= FIRST_LINK_ROW && i <= LAST_LINK_ROW)
                {
                    DataGridViewLinkCell^ link = gcnew DataGridViewLinkCell();
                    grid->Rows[i]->Cells[1] = link;
                    link->Value = "go to:";
                }
            }
            grid->CellContentClick += gcnew DataGridViewCellEventHandler(this, &DataInspector::grid_CellContentClick);

            Panel^ arrows = gcnew Panel();
            arrows->Dock = DockStyle::Top;
            arrows->Height = 32;
            array<String^>^ captions = { L"|\u25C0", L"\u25C0", L"\u25B6", L"\u25B6|" };
            array<String^>^ tips = { "First byte", "Previous value", "Next value", "Last byte" };
            ToolTip^ tooltip = gcnew ToolTip();
            for (int i = 0; i < captions->Length; ++i)
            {
                Button^ button = gcnew Button();
                button->Text = captions[i];
                button->Tag = i;
                button->Location = System::Drawing::Point(4 + i * 40, 4);
                button->Size = System::Drawing::Size(36, 24);
                button->Click += gcnew EventHandler(this, &DataInspector::arrow_Click);
                tooltip->SetToolTip(button, tips[i]);
                arrows->Controls->Add(button);
            }

            Panel^ options = gcnew Panel();
            options->Dock = DockStyle::Bottom;
            options->Height = 80;
            GroupBox^ order = gcnew GroupBox();
            order->Text = "Byte order";
            order->Location = System::Drawing::Point(4, 2);
            order->Size = System::Drawing::Size(300, 46);
            little_endian = gcnew RadioButton();
            little_endian->Text = "Little endian";
            little_endian->Checked = true;
            little_endian->AutoSize = true;
            little_endian->Location = System::Drawing::Point(10, 18);
            little_endian->CheckedChanged += gcnew EventHandler(this, &DataInspector::option_Changed);
            big_endian = gcnew RadioButton();
            big_endian->Text = "Big endian";
            big_endian->AutoSize = true;
            big_endian->Location = System::Drawing::Point(160, 18);
            order->Controls->Add(little_endian);
            order->Controls->Add(big_endian);
            hex_basis = gcnew CheckBox();
            hex_basis->Text = "Hexadecimal basis (for integral numbers)";
            hex_basis->AutoSize = true;
            hex_basis->Location = System::Drawing::Point(8, 56);
            hex_basis->CheckedChanged += gcnew EventHandler(this, &DataInspector::option_Changed);
            options->Controls->Add(order);
            options->Controls->Add(hex_basis);

            // Docking works from the last control added, so the grid goes in first
            Controls->Add(grid);
            Controls->Add(arrows);
            Controls->Add(options);
        }

        void ShowBytes(array<Byte>^ bytes)
        {
            data = bytes == nullptr ? gcnew array<Byte>(0) : bytes;
            Render();
        }

    private:
        void grid_CellContentClick(Object^, DataGridViewCellEventArgs^ e)
        {
            if (e->ColumnIndex != 1 || e->RowIndex < FIRST_LINK_ROW || e->RowIndex > LAST_LINK_ROW) return;
            Object^ value = grid->Rows[e->RowIndex]->Cells[2]->Tag;
            if (value != nullptr) GoToRequested(safe_cast<Decimal>(value));
        }

        void arrow_Click(Object^ sender, EventArgs^)
        {
            int step = 1;
            if (grid->CurrentRow != nullptr && grid->CurrentRow->Tag != nullptr)
                step = safe_cast<int>(grid->CurrentRow->Tag);
            NavigateRequested(safe_cast<int>(safe_cast<Button^>(sender)->Tag), step);
        }

        void option_Changed(Object^, EventArgs^) { Render(); }

        // value is kept on the cell for "go to:"; step is the size the arrows move by
        void Put(int row, String^ text, int step, Object^ value)
        {
            DataGridViewCell^ cell = grid->Rows[row]->Cells[2];
            cell->Value = text;
            cell->Tag = value;
            cell->Style->ForeColor = text->StartsWith("Invalid") || text->EndsWith("invalid")
                ? System::Drawing::Color::Gray : grid->DefaultCellStyle->ForeColor;
            grid->Rows[row]->Tag = step;
        }

        // The first "count" bytes in little-endian order, or nullptr if there are not enough
        array<Byte>^ Take(int count)
        {
            if (data->Length < count) return nullptr;
            array<Byte>^ result = gcnew array<Byte>(count);
            Array::Copy(data, result, count);
            if (big_endian->Checked) Array::Reverse(result);
            return result;
        }

        void PutSigned(int row, Int64 value, int step)
        {
            Put(row, hex_basis->Checked ? NumberText::Signed(value, "X") : value.ToString(), step, Decimal(value));
        }

        void PutUnsigned(int row, UInt64 value, int step)
        {
            Put(row, hex_basis->Checked ? "0x" + value.ToString("X") : value.ToString(), step, Decimal(value));
        }

        void RenderIntegers()
        {
            array<int>^ sizes = { 1, 2, 3, 4, 8 };
            for (int k = 0; k < sizes->Length; ++k)
            {
                int size = sizes[k];
                int row = FIRST_LINK_ROW + k * 2;
                array<Byte>^ b = Take(size);
                if (b == nullptr)
                {
                    Put(row, "Invalid", size, nullptr);
                    Put(row + 1, "Invalid", size, nullptr);
                    continue;
                }
                UInt64 raw = 0;
                for (int i = size - 1; i >= 0; --i) raw = (raw << 8) | b[i];
                Int64 value = (Int64)raw;
                if (size < 8 && (raw & (1ULL << (size * 8 - 1))) != 0)
                    value -= (Int64)(1ULL << (size * 8));
                PutSigned(row, value, size);
                PutUnsigned(row + 1, raw, size);
            }
        }

        void RenderLeb128(int row, bool isSigned)
        {
            UInt64 result = 0;
            int shift = 0;
            for (int i = 0; i < data->Length && i < 10; ++i)
            {
                Byte b = data[i];
                result |= (UInt64)(b & 0x7F) << shift;
                shift += 7;
                if ((b & 0x80) != 0) continue;
                if (!isSigned)
                {
                    if (i == 9 && b > 1) break;     // more than 64 bits
                    PutUnsigned(row, result, i + 1);
                    return;
                }
                if (shift < 64 && (b & 0x40) != 0) result |= UInt64::MaxValue << shift;
                PutSigned(row, (Int64)result, i + 1);
                return;
            }
            Put(row, "Invalid", 1, nullptr);
        }

        void RenderUtf8(int row)
        {
            if (data->Length == 0) { Put(row, "Invalid", 1, nullptr); return; }
            int lead = data[0];
            int count = lead < 0x80 ? 1 : (lead & 0xE0) == 0xC0 ? 2 : (lead & 0xF0) == 0xE0 ? 3
                : (lead & 0xF8) == 0xF0 ? 4 : 0;
            if (count == 0) { Put(row, "Invalid lead byte", 1, nullptr); return; }
            int code = count == 1 ? lead : lead & (0x7F >> count);
            array<String^>^ ordinal = { "1st", "2nd", "3rd" };
            for (int i = 1; i < count; ++i)
            {
                if (i >= data->Length || (data[i] & 0xC0) != 0x80)
                {
                    Put(row, ordinal[i - 1] + " continuation byte invalid", 1, nullptr);
                    return;
                }
                code = (code << 6) | (data[i] & 0x3F);
            }
            array<int>^ minimum = { 0, 0x80, 0x800, 0x10000 };
            if (code < minimum[count - 1] || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF))
            {
                Put(row, "Invalid code point", count, nullptr);
                return;
            }
            String^ glyph = code < 0x20 ? "" : Char::ConvertFromUtf32(code);
            Put(row, glyph + " (U+" + code.ToString("X4") + ")", count, nullptr);
        }

        static String^ DateText(DateTime value)
        {
            return value.ToString(value.TimeOfDay == TimeSpan::Zero ? "M/d/yyyy" : "M/d/yyyy h:mm:ss tt",
                CultureInfo::InvariantCulture);
        }

        static String^ DosDate(UInt16 v)
        {
            int day = v & 31, month = (v >> 5) & 15, year = 1980 + (v >> 9);
            if (month < 1 || month > 12 || day < 1 || day > DateTime::DaysInMonth(year, month)) return "Invalid";
            return DateTime(year, month, day).ToString("M/d/yyyy", CultureInfo::InvariantCulture);
        }

        static String^ DosTime(UInt16 v)
        {
            int second = (v & 31) * 2, minute = (v >> 5) & 63, hour = v >> 11;
            if (hour > 23 || minute > 59 || second > 59) return "Invalid";
            return DateTime(2000, 1, 1, hour, minute, second).ToString("h:mm:ss tt", CultureInfo::InvariantCulture);
        }

        static String^ UnixTime(Int64 seconds)
        {
            // Up to the end of year 9999
            if (seconds < 0 || seconds > 253402300799LL) return "Invalid";
            return DateText(DateTime(1970, 1, 1).AddSeconds((double)seconds));
        }

        void Render()
        {
            array<Byte>^ one = Take(1);
            Put(0, one == nullptr ? "Invalid" : Convert::ToString((int)one[0], 2)->PadLeft(8, '0'), 1, nullptr);
            RenderIntegers();
            RenderLeb128(11, true);
            RenderLeb128(12, false);

            String^ ansi = "Invalid";
            if (one != nullptr)
            {
                ansi = System::Text::Encoding::Default->GetString(one);
                if (ansi->Length > 0 && Char::IsControl(ansi, 0)) ansi = "";
            }
            Put(13, ansi, 1, nullptr);

            array<Byte>^ two = Take(2);
            String^ wide = "Invalid";
            if (two != nullptr)
            {
                wchar_t c = (wchar_t)BitConverter::ToUInt16(two, 0);
                wide = Char::IsControl(c) ? "" : Char::IsSurrogate(c) ? "Invalid" : gcnew String(c, 1);
            }
            Put(14, wide, 2, nullptr);
            RenderUtf8(15);

            array<Byte>^ four = Take(4);
            array<Byte>^ eight = Take(8);
            Put(16, four == nullptr ? "Invalid"
                : ((double)BitConverter::ToSingle(four, 0)).ToString("G15", CultureInfo::InvariantCulture), 4, nullptr);
            Put(17, eight == nullptr ? "Invalid"
                : BitConverter::ToDouble(eight, 0).ToString("G15", CultureInfo::InvariantCulture), 8, nullptr);

            String^ ole = "Invalid";
            String^ fileTime = "Invalid";
            if (eight != nullptr)
            {
                try { ole = DateText(DateTime::FromOADate(BitConverter::ToDouble(eight, 0))); }
                catch (ArgumentException^) {}
                try { fileTime = DateText(DateTime::FromFileTimeUtc(BitConverter::ToInt64(eight, 0))); }
                catch (ArgumentException^) {}
            }
            Put(18, ole, 8, nullptr);
            Put(19, fileTime, 8, nullptr);

            Put(20, two == nullptr ? "Invalid" : DosDate(BitConverter::ToUInt16(two, 0)), 2, nullptr);
            Put(21, two == nullptr ? "Invalid" : DosTime(BitConverter::ToUInt16(two, 0)), 2, nullptr);
            String^ dos = "Invalid";
            if (four != nullptr)
            {
                // Low word is the time, high word the date
                String^ time = DosTime(BitConverter::ToUInt16(four, 0));
                String^ date = DosDate(BitConverter::ToUInt16(four, 2));
                if (time != "Invalid" && date != "Invalid") dos = date + " " + time;
            }
            Put(22, dos, 4, nullptr);
            Put(23, four == nullptr ? "Invalid" : UnixTime(BitConverter::ToInt32(four, 0)), 4, nullptr);
            Put(24, eight == nullptr ? "Invalid" : UnixTime(BitConverter::ToInt64(eight, 0)), 8, nullptr);

            String^ guid = "Invalid";
            if (data->Length >= 16)
            {
                array<Byte>^ g = gcnew array<Byte>(16);
                Array::Copy(data, g, 16);
                if (big_endian->Checked)
                {
                    Array::Reverse(g, 0, 4);
                    Array::Reverse(g, 4, 2);
                    Array::Reverse(g, 6, 2);
                }
                guid = Guid(g).ToString("B")->ToUpperInvariant();
            }
            Put(25, guid, 16, nullptr);

            array<int>^ bits = { 16, 32, 64 };
            for (int i = 0; i < bits->Length; ++i)
            {
                int length = 1;
                String^ text = data->Length == 0 ? "Invalid" : Capstone::Decode(data, bits[i], length);
                Put(26 + i, text, length, nullptr);
            }
        }
    };
}
