#pragma once
#include "Theme.h"
#include "MemoryHelper.h"
#include "MemoryViewByteProvider.h"
#include "DataInspector.h"
#include "SelectBlockDialog.h"

namespace PS4_Cheater
{
    using namespace System;
    using namespace System::Windows::Forms;
    using namespace Be::Windows::Forms;
    using System::Drawing::Color;

    // HexBox prints "~~~~~~~~" for addresses above 8 digits, which PS4 memory often has.
    // This repaints the address column in that case.
    public ref class AddressHexBox : HexBox
    {
    private:
        System::Reflection::FieldInfo^ startByte = HexBox::typeid->GetField("_startByte",
            System::Reflection::BindingFlags::Instance | System::Reflection::BindingFlags::NonPublic);

        long long FirstVisibleByte()
        {
            return startByte == nullptr ? 0 : safe_cast<long long>(startByte->GetValue(this));
        }

    public:
        bool IsTextColumn(System::Drawing::Point point)
        {
            return point.X >= 4 + 60 * CharSize.Width;
        }

        // The selection exactly as the decoded column shows it
        void CopyDecodedText()
        {
            if (ByteProvider == nullptr || SelectionLength <= 0) return;
            System::Text::StringBuilder^ text = gcnew System::Text::StringBuilder();
            for (long long i = 0; i < SelectionLength; ++i)
            {
                Byte b = ByteProvider->ReadByte(SelectionStart + i);
                bool printable = b > 0x1F && !(b > 0x7E && b < 0xA0);
                text->Append(printable ? (wchar_t)b : L'.');
            }
            Clipboard::SetText(text->ToString());
        }

        // Byte under a point in the hex or text columns, or -1
        long long ByteAt(System::Drawing::Point point)
        {
            if (ByteProvider == nullptr) return -1;
            float w = CharSize.Width;
            float hexLeft = 4 + 10 * w;
            float textLeft = hexLeft + 50 * w;
            int column = -1;
            if (point.X >= hexLeft && point.X < hexLeft + 48 * w) column = (int)((point.X - hexLeft) / (3 * w));
            else if (point.X >= textLeft && point.X < textLeft + 16 * w) column = (int)((point.X - textLeft) / w);
            if (column < 0 || column > 15) return -1;
            long long index = FirstVisibleByte() + (int)(point.Y / CharSize.Height) * 16 + column;
            return index < ByteProvider->Length ? index : -1;
        }

    protected:
        virtual void OnPaint(PaintEventArgs^ e) override
        {
            HexBox::OnPaint(e);
            if (ByteProvider == nullptr || startByte == nullptr) return;
            UInt64 last = (UInt64)LineInfoOffset + (UInt64)ByteProvider->Length - 1;
            if (last <= 0xFFFFFFFFULL) return;

            float w = CharSize.Width, h = CharSize.Height;
            int digits = last.ToString("X")->Length;
            System::Drawing::SolidBrush^ back = gcnew System::Drawing::SolidBrush(BackColor);
            System::Drawing::SolidBrush^ fore = gcnew System::Drawing::SolidBrush(
                InfoForeColor != Color::Empty ? InfoForeColor : ForeColor);
            // Shrink the text if an address is wider than the 10-character column
            System::Drawing::Font^ font = digits <= 10 ? Font
                : gcnew System::Drawing::Font(Font->FontFamily, Font->Size * 10.0f / digits);
            e->Graphics->FillRectangle(back, 0.0f, 0.0f, 4 + 10 * w - 1, (float)Height);
            long long first = FirstVisibleByte();
            for (int row = 0; row * h < Height && first + row * 16 < ByteProvider->Length; ++row)
            {
                UInt64 address = (UInt64)(LineInfoOffset + first + row * 16);
                e->Graphics->DrawString(address.ToString("X"), font, fore, 4.0f, row * h,
                    System::Drawing::StringFormat::GenericTypographic);
            }
            delete back;
            delete fore;
            if (font != Font) delete font;
        }
    };

    public ref class HexEditor : Form
    {
    private:
        literal int page_size = 8 * 1024 * 1024;
        literal int MAX_SEARCH_BYTES = 8;
        literal int TOOLS_WIDTH = 240;
        literal int INSPECTOR_WIDTH = 340;
        MappedSection^ section;
        MemoryHelper^ memoryHelper;
        int page, page_count;
        int initialOffset;
        bool updatingPage;
        long long lastMatch;
        String^ lastQuery;

        Panel^ hex_panel;
        Panel^ header;
        AddressHexBox^ hexBox;
        DataInspector^ inspector;
        ComboBox^ page_list;
        TextBox^ input_box;
        Label^ matches_label;
        Label^ status_label;
        System::Windows::Forms::ContextMenuStrip^ hex_menu;
        ToolStripItem^ copy_item;
        bool copyAsText;                 // the last right-click was on the decoded text

    public:
        HexEditor(MemoryHelper^ helper, int offset, MappedSection^ mappedSection)
        {
            InitializeComponent();
            // A hex-editor window must stay bound to the process it was opened for.
            // The main form's helper follows the currently selected PID, which may change
            // while this window remains open.
            if (helper == nullptr || Util::DefaultProcessID == 0)
                throw gcnew InvalidOperationException("Select a process before opening the hex editor.");
            memoryHelper = gcnew MemoryHelper(false, Util::DefaultProcessID);
            section = mappedSection;
            if (section == nullptr || section->Length <= 0)
                throw gcnew ArgumentException("The selected memory section is empty.");
            if (offset < 0 || offset >= section->Length)
                throw gcnew ArgumentOutOfRangeException("offset");
            initialOffset = offset;
            page = -1;
            lastMatch = -1;
            page_count = section->Length / page_size + (section->Length % page_size != 0 ? 1 : 0);

            for (int i = 0; i < page_count; ++i)
            {
                UInt64 start = section->Start + (UInt64)i * page_size;
                UInt64 end = section->Start + Math::Min((UInt64)(i + 1) * page_size, (UInt64)section->Length);
                page_list->Items->Add((i + 1).ToString() + String::Format(" 0x{0:X}-0x{1:X}", start, end));
            }
        }

    private:
        property MemoryViewByteProvider^ Provider
        {
            MemoryViewByteProvider^ get() { return dynamic_cast<MemoryViewByteProvider^>(hexBox->ByteProvider); }
        }

        // Cursor position counted from the start of the section
        property long long Position
        {
            long long get()
            {
                return (long long)Math::Max(page, 0) * page_size + Math::Max(hexBox->SelectionStart, 0LL);
            }
        }

        void ShowWarning(String^ text)
        {
            MessageBox::Show(this, text, "Hex Editor", MessageBoxButtons::OK, MessageBoxIcon::Warning);
        }

        array<Byte>^ ReadPage(int index)
        {
            int size = Math::Min((int)page_size, section->Length - page_size * index);
            if (size <= 0) throw gcnew InvalidOperationException("The selected memory page is empty.");
            return memoryHelper->ReadMemory(section->Start + (UInt64)index * page_size, size);
        }

        // Asks before staged edits would be thrown away
        bool CanLeavePage()
        {
            if (Provider == nullptr || !Provider->HasChanges()) return true;
            return MessageBox::Show(this, "Discard the changes that have not been saved on this page?",
                "Hex Editor", MessageBoxButtons::YesNo, MessageBoxIcon::Warning)
                == System::Windows::Forms::DialogResult::Yes;
        }

        bool LoadPage(int index)
        {
            if (index == page) return true;
            if (index < 0 || index >= page_count || !CanLeavePage()) return false;
            try
            {
                array<Byte>^ data = ReadPage(index);
                page = index;
                hexBox->LineInfoOffset = (long long)(section->Start + (UInt64)index * page_size);
                MemoryViewByteProvider^ provider = gcnew MemoryViewByteProvider(data);
                provider->Changed += gcnew EventHandler(this, &HexEditor::bytes_Changed);
                hexBox->ByteProvider = provider;
                lastMatch = -1;
                matches_label->Text = "";
                return true;
            }
            catch (Exception^ e)
            {
                ShowWarning("Could not read this memory page: " + e->Message);
                return false;
            }
        }

        void SyncPageList()
        {
            updatingPage = true;
            page_list->SelectedIndex = page;
            updatingPage = false;
        }

        // Selects "length" bytes at a section offset, changing page if needed
        void GoTo(long long position, long long length, bool alignTop)
        {
            position = Math::Max(0LL, Math::Min(position, (long long)section->Length - 1));
            bool loaded = LoadPage((int)(position / page_size));
            SyncPageList();
            if (!loaded) return;

            long long local = position - (long long)page * page_size;
            long long size = Provider->Length;
            if (alignTop)
            {
                long long bottom = (local / 16 + Math::Max(hexBox->VerticalByteCount - 1, 0)) * 16;
                hexBox->ScrollByteIntoView(Math::Min(bottom, size - 1));
            }
            hexBox->SelectionStart = local;
            hexBox->SelectionLength = Math::Min(length, size - local);
            UpdateInspector();
        }

        void UpdateInspector()
        {
            if (Provider == nullptr || hexBox->SelectionStart < 0)
            {
                inspector->ShowBytes(nullptr);
                return;
            }
            long long start = hexBox->SelectionStart;
            int count = (int)Math::Max(0LL, Math::Min(16LL, Provider->Length - start));
            array<Byte>^ bytes = gcnew array<Byte>(count);
            for (int i = 0; i < count; ++i) bytes[i] = Provider->ReadByte(start + i);
            inspector->ShowBytes(bytes);
        }

        void bytes_Changed(Object^, EventArgs^)
        {
            hexBox->Invalidate();
            UpdateInspector();
        }

        void selection_Changed(Object^, EventArgs^) { UpdateInspector(); }

        void Form_Load(Object^, EventArgs^)
        {
            // End the hex panel right after the decoded text and its scroll bar.
            // RequiredWidth leaves out the control's 4 px left margin; 2 px keep the text clear.
            hex_panel->Width = hexBox->RequiredWidth + 6;
            int height = Math::Min(760, Screen::FromControl(this)->WorkingArea.Height - 60);
            ClientSize = System::Drawing::Size(hex_panel->Width + TOOLS_WIDTH + INSPECTOR_WIDTH, height);
            MinimumSize = System::Drawing::Size(Width, 420);
            MaximumSize = System::Drawing::Size(Width, Int16::MaxValue);
            CenterToScreen();
            header->Invalidate();
            GoTo(initialOffset, 4, true);
        }

        void previous_btn_Click(Object^, EventArgs^) { GoTo(Position - 1, 1, false); }
        void next_btn_Click(Object^, EventArgs^) { GoTo(Position + 1, 1, false); }

        void inspector_Navigate(int action, int step)
        {
            long long target = action == 0 ? 0
                : action == 1 ? Position - step
                : action == 2 ? Position + step
                : (long long)section->Length - 1;
            GoTo(target, 1, false);
        }

        // A value that is an address in this section is followed as a pointer; otherwise it is
        // an offset from the section start, and a negative value moves back from the cursor.
        void inspector_GoTo(Decimal value)
        {
            Decimal start = Decimal(section->Start);
            Decimal length = Decimal(section->Length);
            Decimal target;
            if (value >= start && value < start + length) target = value - start;
            else if (value >= Decimal(0)) target = value;
            else target = Decimal(Position) + value;

            if (target < Decimal(0) || target >= length)
            {
                status_label->Text = "That value points outside this memory section.";
                return;
            }
            status_label->Text = "";
            GoTo(Decimal::ToInt64(target), 1, true);
        }

        void page_list_SelectedIndexChanged(Object^, EventArgs^)
        {
            if (updatingPage || page < 0 || page_list->SelectedIndex < 0 || page_list->SelectedIndex == page) return;
            GoTo((long long)page_list->SelectedIndex * page_size, 1, true);
        }

        void save_btn_Click(Object^, EventArgs^)
        {
            MemoryViewByteProvider^ provider = Provider;
            if (provider == nullptr || !provider->HasChanges()) return;

            try
            {
                // Neighbouring bytes are written together
                System::Collections::Generic::List<int>^ changed =
                    gcnew System::Collections::Generic::List<int>(provider->change_list);
                for (int i = 0; i < changed->Count;)
                {
                    int count = 1;
                    while (i + count < changed->Count && changed[i + count] == changed[i] + count) ++count;
                    array<Byte>^ run = gcnew array<Byte>(count);
                    for (int j = 0; j < count; ++j) run[j] = provider->ReadByte(changed[i] + j);
                    memoryHelper->WriteMemory(section->Start + (UInt64)page * page_size + (UInt64)changed[i], run);
                    i += count;
                }
                provider->change_list->Clear();
                provider->ApplyChanges();
                status_label->Text = "Changes saved.";
            }
            catch (Exception^ e) { ShowWarning("Could not save the modified bytes: " + e->Message); }
        }

        void select_btn_Click(Object^, EventArgs^)
        {
            if (Provider == nullptr) return;
            SelectBlockDialog^ dialog = gcnew SelectBlockDialog((long long)section->Start, section->Length,
                page_size, Position, Math::Max(hexBox->SelectionLength, 1LL));
            if (dialog->ShowDialog(this) == System::Windows::Forms::DialogResult::OK)
                GoTo(dialog->First, dialog->Count, false);
            delete dialog;
        }

        // Re-reads the bytes in place, so scroll position and selection stay where they are.
        // Edits that have not been saved yet are kept.
        void refresh_btn_Click(Object^, EventArgs^)
        {
            if (Provider == nullptr) return;
            try
            {
                array<Byte>^ data = ReadPage(page);
                for (int i = 0; i < data->Length && i < Provider->Length; ++i)
                    if (!Provider->change_list->Contains(i)) Provider->Bytes[i] = data[i];
                hexBox->Invalidate();
                UpdateInspector();
            }
            catch (Exception^ e) { ShowWarning("Could not refresh this memory page: " + e->Message); }
        }

        // Counts every match on the page; pressing again moves to the next one
        void find_Click(Object^, EventArgs^)
        {
            if (Provider == nullptr) return;
            array<Byte>^ pattern;
            try
            {
                pattern = NumberText::ParseBytes(input_box->Text);
                if (pattern->Length == 0) throw gcnew FormatException("Enter the bytes to search for.");
                if (pattern->Length > MAX_SEARCH_BYTES)
                    throw gcnew FormatException("The search is limited to 8 bytes.");
            }
            catch (FormatException^ e)
            {
                ShowWarning(e->Message);
                return;
            }

            String^ query = NumberText::Bytes(pattern);
            bool again = query == lastQuery && hexBox->SelectionStart == lastMatch;
            long long from = again ? lastMatch + 1 : 0;

            array<Byte>^ data = gcnew array<Byte>((int)Provider->Length);
            for (int i = 0; i < data->Length; ++i) data[i] = Provider->ReadByte(i);
            int count = 0;
            long long first = -1, next = -1;
            for (int i = Array::IndexOf(data, pattern[0]); i >= 0 && i <= data->Length - pattern->Length;
                i = Array::IndexOf(data, pattern[0], i + 1))
            {
                int j = 1;
                while (j < pattern->Length && data[i + j] == pattern[j]) ++j;
                if (j != pattern->Length) continue;
                ++count;
                if (first < 0) first = i;
                if (next < 0 && i >= from) next = i;
            }

            String^ noun = count == 1 ? " match" : " matches";
            matches_label->Text = "Found " + count.ToString() + noun;
            if (count == 0)
            {
                String^ message = page_count > 1 ? "No matches were found on this page." : "No matches were found.";
                MessageBox::Show(this, message,
                    "Search for Bytes", MessageBoxButtons::OK, MessageBoxIcon::Information);
                return;
            }
            lastQuery = query;
            lastMatch = next >= 0 ? next : first;
            hexBox->SelectionStart = lastMatch;
            hexBox->SelectionLength = pattern->Length;
            UpdateInspector();
        }

        void input_box_KeyDown(Object^, KeyEventArgs^ e)
        {
            if (e->KeyCode != Keys::Enter) return;
            e->SuppressKeyPress = true;
            find_Click(nullptr, EventArgs::Empty);
        }

        // Right-clicking outside the selection moves the cursor to the clicked byte
        void hexBox_MouseDown(Object^, MouseEventArgs^ e)
        {
            if (e->Button != System::Windows::Forms::MouseButtons::Right) return;
            copyAsText = hexBox->IsTextColumn(e->Location);
            copy_item->Text = copyAsText ? "Copy Text" : "Copy Hex";
            long long index = hexBox->ByteAt(e->Location);
            if (index < 0) return;
            long long start = hexBox->SelectionStart;
            if (index >= start && index < start + hexBox->SelectionLength) return;
            hexBox->SelectionStart = index;
            hexBox->SelectionLength = 1;
        }

        void hex_menu_Opening(Object^, System::ComponentModel::CancelEventArgs^)
        {
            copy_item->Enabled = hexBox->SelectionLength > 0;
            hex_menu->Items[hex_menu->Items->Count - 1]->Enabled = Provider != nullptr && hexBox->SelectionStart >= 0;   // Fill Bytes
        }
        void copy_Click(Object^, EventArgs^)
        {
            if (copyAsText) hexBox->CopyDecodedText();
            else hexBox->CopyHex();
        }
        void select_all_Click(Object^, EventArgs^) { hexBox->SelectAll(); }

        void fill_Click(Object^, EventArgs^)
        {
            if (Provider == nullptr || hexBox->SelectionStart < 0) return;
            long long start = hexBox->SelectionStart;
            long long selected = hexBox->SelectionLength;

            Form^ dialog = gcnew Form();
            dialog->Text = "Fill Bytes";
            dialog->FormBorderStyle = System::Windows::Forms::FormBorderStyle::FixedDialog;
            dialog->StartPosition = FormStartPosition::CenterParent;
            dialog->MinimizeBox = false;
            dialog->MaximizeBox = false;
            dialog->ShowInTaskbar = false;
            dialog->ClientSize = System::Drawing::Size(360, 125);

            Label^ prompt = gcnew Label();
            prompt->Text = selected > 1
                ? "Hex values, repeated over the " + selected.ToString() + " selected bytes:"
                : "Hex values to write from the cursor:";
            prompt->AutoSize = true;
            prompt->Location = System::Drawing::Point(10, 12);
            TextBox^ entry = gcnew TextBox();
            entry->Location = System::Drawing::Point(10, 34);
            entry->Width = 340;
            Label^ note = gcnew Label();
            note->Text = "Example: 90 90 90. Use Save Changes to write to the PS4.";
            note->AutoSize = true;
            note->Location = System::Drawing::Point(10, 62);
            Button^ ok = gcnew Button();
            ok->Text = "Fill";
            ok->DialogResult = System::Windows::Forms::DialogResult::OK;
            ok->Location = System::Drawing::Point(194, 90);
            Button^ cancel = gcnew Button();
            cancel->Text = "Cancel";
            cancel->DialogResult = System::Windows::Forms::DialogResult::Cancel;
            cancel->Location = System::Drawing::Point(275, 90);
            dialog->Controls->Add(prompt);
            dialog->Controls->Add(entry);
            dialog->Controls->Add(note);
            dialog->Controls->Add(ok);
            dialog->Controls->Add(cancel);
            dialog->AcceptButton = ok;
            dialog->CancelButton = cancel;
            Theme::Apply(dialog);

            // Ask again if the input is not usable
            while (dialog->ShowDialog(this) == System::Windows::Forms::DialogResult::OK)
            {
                try
                {
                    array<Byte>^ pattern = NumberText::ParseBytes(entry->Text);
                    if (pattern->Length == 0) throw gcnew FormatException("Enter at least one byte.");
                    long long count = selected > 1 ? selected : pattern->Length;
                    if (start + count > Provider->Length)
                        throw gcnew FormatException("Those bytes would run past the end of this page.");
                    Provider->Fill(start, count, pattern);
                    hexBox->SelectionStart = start;
                    hexBox->SelectionLength = count;
                    break;
                }
                catch (FormatException^ e) { ShowWarning(e->Message); }
            }
            delete dialog;
        }

        void header_Paint(Object^, PaintEventArgs^ e)
        {
            float w = hexBox->CharSize.Width;
            float hexLeft = 4 + 10 * w;
            System::Drawing::Font^ small = gcnew System::Drawing::Font("Consolas", 7.5f);
            System::Drawing::SolidBrush^ brush = gcnew System::Drawing::SolidBrush(Theme::Navy());
            System::Drawing::StringFormat^ centred = gcnew System::Drawing::StringFormat();
            centred->Alignment = System::Drawing::StringAlignment::Center;

            e->Graphics->DrawString("Offset", hexBox->Font, brush, 2.0f, 2.0f);
            for (int i = 0; i < 16; ++i)
                // Centred over the two digits of each byte
                e->Graphics->DrawString("0x" + i.ToString("X"), small, brush,
                    hexLeft + i * 3 * w + w, 4.0f, centred);
            e->Graphics->DrawString("Decoded text", hexBox->Font, brush, hexLeft + 50 * w - 2, 2.0f);

            delete small;
            delete brush;
            delete centred;
        }

        Button^ AddButton(Control^ parent, String^ text, int x, int y, int width, EventHandler^ click)
        {
            Button^ button = gcnew Button();
            button->Text = text;
            button->Location = System::Drawing::Point(x, y);
            button->Size = System::Drawing::Size(width, 26);
            button->Click += click;
            parent->Controls->Add(button);
            return button;
        }

        Label^ AddLabel(Control^ parent, String^ text, int x, int y)
        {
            Label^ label = gcnew Label();
            label->Text = text;
            label->AutoSize = true;
            label->Location = System::Drawing::Point(x, y);
            parent->Controls->Add(label);
            return label;
        }

        void InitializeComponent()
        {
            SuspendLayout();
            AutoScaleMode = System::Windows::Forms::AutoScaleMode::None;
            ClientSize = System::Drawing::Size(1130, 720);

            hexBox = gcnew AddressHexBox();
            hexBox->Dock = DockStyle::Fill;
            hexBox->BorderStyle = System::Windows::Forms::BorderStyle::None;
            hexBox->BytesPerLine = 16;
            hexBox->UseFixedBytesPerLine = true;
            hexBox->LineInfoVisible = true;
            hexBox->ShadowSelectionColor = Color::FromArgb(100, 60, 188, 255);
            hexBox->ShadowSelectionVisible = false;
            hexBox->StringViewVisible = true;
            hexBox->VScrollBarVisible = true;
            // A fixed-width font keeps the columns aligned with the offset header
            hexBox->Font = gcnew System::Drawing::Font("Consolas", 9.75f);
            hexBox->SelectionStartChanged += gcnew EventHandler(this, &HexEditor::selection_Changed);
            hexBox->SelectionLengthChanged += gcnew EventHandler(this, &HexEditor::selection_Changed);
            hexBox->MouseDown += gcnew MouseEventHandler(this, &HexEditor::hexBox_MouseDown);

            hex_menu = gcnew System::Windows::Forms::ContextMenuStrip();
            hex_menu->Items->Add(gcnew ToolStripMenuItem("Copy Hex", nullptr,
                gcnew EventHandler(this, &HexEditor::copy_Click)));
            copy_item = hex_menu->Items[0];
            hex_menu->Items->Add(gcnew ToolStripMenuItem("Select All", nullptr,
                gcnew EventHandler(this, &HexEditor::select_all_Click)));
            hex_menu->Items->Add(gcnew ToolStripSeparator());
            hex_menu->Items->Add(gcnew ToolStripMenuItem("Fill Bytes...", nullptr,
                gcnew EventHandler(this, &HexEditor::fill_Click)));
            hex_menu->Opening += gcnew System::ComponentModel::CancelEventHandler(this, &HexEditor::hex_menu_Opening);
            hexBox->ContextMenuStrip = hex_menu;

            header = gcnew Panel();
            header->Dock = DockStyle::Top;
            header->Height = 22;
            header->Paint += gcnew PaintEventHandler(this, &HexEditor::header_Paint);

            hex_panel = gcnew Panel();
            hex_panel->Dock = DockStyle::Left;
            hex_panel->Width = 560;
            hex_panel->Controls->Add(hexBox);
            hex_panel->Controls->Add(header);

            Panel^ tools = gcnew Panel();
            tools->Dock = DockStyle::Left;
            tools->Width = TOOLS_WIDTH;
            AddButton(tools, "Previous", 12, 22, 105, gcnew EventHandler(this, &HexEditor::previous_btn_Click));
            AddButton(tools, "Next", 123, 22, 105, gcnew EventHandler(this, &HexEditor::next_btn_Click));
            page_list = gcnew ComboBox();
            page_list->DropDownStyle = ComboBoxStyle::DropDownList;
            page_list->Location = System::Drawing::Point(12, 62);
            page_list->Width = 216;
            page_list->SelectedIndexChanged += gcnew EventHandler(this, &HexEditor::page_list_SelectedIndexChanged);
            tools->Controls->Add(page_list);
            AddButton(tools, "Refresh", 12, 98, 216, gcnew EventHandler(this, &HexEditor::refresh_btn_Click));
            AddButton(tools, "Save Changes", 12, 132, 216, gcnew EventHandler(this, &HexEditor::save_btn_Click));

            AddButton(tools, "Select Offsets", 12, 166, 216, gcnew EventHandler(this, &HexEditor::select_btn_Click));

            AddLabel(tools, "Search Hex Data (up to 8 bytes)", 12, 218);
            input_box = gcnew TextBox();
            input_box->Location = System::Drawing::Point(12, 238);
            input_box->Width = 216;
            input_box->BorderStyle = System::Windows::Forms::BorderStyle::FixedSingle;
            input_box->KeyDown += gcnew KeyEventHandler(this, &HexEditor::input_box_KeyDown);
            tools->Controls->Add(input_box);
            AddButton(tools, "Search for Bytes", 12, 266, 108, gcnew EventHandler(this, &HexEditor::find_Click));
            matches_label = AddLabel(tools, "", 124, 272);
            status_label = AddLabel(tools, "", 12, 306);
            status_label->MaximumSize = System::Drawing::Size(216, 0);

            inspector = gcnew DataInspector();
            inspector->Dock = DockStyle::Fill;
            inspector->GoToRequested += gcnew Action<Decimal>(this, &HexEditor::inspector_GoTo);
            inspector->NavigateRequested += gcnew Action<int, int>(this, &HexEditor::inspector_Navigate);

            // Docking works from the last control added: hex view, then tools, then inspector
            Controls->Add(inspector);
            Controls->Add(tools);
            Controls->Add(hex_panel);

            FormBorderStyle = System::Windows::Forms::FormBorderStyle::Sizable;
            MaximizeBox = false;
            Text = "Hex Editor";
            Load += gcnew EventHandler(this, &HexEditor::Form_Load);
            Theme::Apply(this);
            ResumeLayout(false);
        }
    };
}
