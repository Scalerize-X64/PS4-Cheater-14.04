#pragma once
#include "Theme.h"
#include "NumberText.h"

namespace PS4_Cheater
{
    using namespace System;
    using namespace System::Windows::Forms;

    // HxD-style "Select block" popup. Offsets may be typed as they appear in the Offset
    // column (an address) or counted from the start of the memory section.
    public ref class SelectBlockDialog : Form
    {
    private:
        TextBox^ start_box;
        TextBox^ end_box;
        TextBox^ length_box;
        RadioButton^ end_radio;
        RadioButton^ length_radio;
        RadioButton^ hex_radio;
        RadioButton^ dec_radio;
        RadioButton^ oct_radio;
        long long sectionStart, sectionLength;
        int pageSize;
        int numberBase;
        bool updating;

    public:
        // The result: offset from the section start, and number of bytes
        property long long First;
        property long long Count;

        SelectBlockDialog(long long start, long long length, int page_size,
            long long cursor, long long selected)
        {
            sectionStart = start;
            sectionLength = length;
            pageSize = page_size;
            numberBase = 16;
            InitializeComponent();

            updating = true;
            start_box->Text = Format(sectionStart + cursor);
            end_box->Text = Format(sectionStart + cursor + selected - 1);
            length_box->Text = Format(selected);
            updating = false;
            ShowMode();
        }

    private:
        String^ Format(long long value)
        {
            if (numberBase == 16) return "0x" + value.ToString("X");
            return Convert::ToString(value, numberBase);
        }

        bool TryRead(String^ text, long long% value)
        {
            String^ s = NumberText::Clean(text);
            if (numberBase == 16 && s->StartsWith("0x", StringComparison::OrdinalIgnoreCase))
                s = s->Substring(2);
            if (s->Length == 0 || s->StartsWith("-")) return false;
            try { value = Convert::ToInt64(s, numberBase); }
            catch (FormatException^) { return false; }
            catch (OverflowException^) { return false; }
            catch (ArgumentException^) { return false; }
            return value >= 0;
        }

        // Turns an address or section offset into a section offset
        bool ToOffset(long long value, long long% offset)
        {
            if (value >= sectionStart && value - sectionStart < sectionLength) offset = value - sectionStart;
            else if (value < sectionLength) offset = value;
            else return false;
            return true;
        }

        // Keeps the greyed field in step with the two that are being edited
        void Recalculate()
        {
            if (updating) return;
            updating = true;
            long long start, other, first, last;
            if (end_radio->Checked)
            {
                bool valid = TryRead(start_box->Text, start) && TryRead(end_box->Text, other)
                    && ToOffset(start, first) && ToOffset(other, last);
                length_box->Text = valid ? Format(Math::Abs(last - first) + 1) : "";
            }
            else
            {
                bool valid = TryRead(start_box->Text, start) && TryRead(length_box->Text, other)
                    && other > 0 && other <= sectionLength && start <= Int64::MaxValue - other;
                end_box->Text = valid ? Format(start + other - 1) : "";
            }
            updating = false;
        }

        void ShowMode()
        {
            bool byEnd = end_radio->Checked;
            end_box->ReadOnly = !byEnd;
            end_box->BackColor = byEnd ? Theme::Snow() : Theme::Frost();
            length_box->ReadOnly = byEnd;
            length_box->BackColor = byEnd ? Theme::Frost() : Theme::Snow();
        }

        void field_Changed(Object^, EventArgs^) { Recalculate(); }

        void mode_Changed(Object^, EventArgs^)
        {
            ShowMode();
            Recalculate();
        }

        void base_Changed(Object^ sender, EventArgs^)
        {
            if (!safe_cast<RadioButton^>(sender)->Checked) return;
            int next = hex_radio->Checked ? 16 : dec_radio->Checked ? 10 : 8;
            array<TextBox^>^ boxes = { start_box, end_box, length_box };
            array<long long>^ values = gcnew array<long long>(3);
            array<bool>^ valid = gcnew array<bool>(3);
            for (int i = 0; i < 3; ++i)
            {
                long long value = 0;
                valid[i] = TryRead(boxes[i]->Text, value);
                values[i] = value;
            }
            numberBase = next;
            updating = true;
            for (int i = 0; i < 3; ++i)
                if (valid[i]) boxes[i]->Text = Format(values[i]);
            updating = false;
        }

        void ok_Click(Object^, EventArgs^)
        {
            long long start, other, first, last;
            String^ error = nullptr;
            if (!TryRead(start_box->Text, start) || !ToOffset(start, first))
                error = "Enter a start offset inside this memory section.";
            else if (end_radio->Checked)
            {
                if (!TryRead(end_box->Text, other) || !ToOffset(other, last))
                    error = "Enter an end offset inside this memory section.";
            }
            else
            {
                if (!TryRead(length_box->Text, other) || other <= 0 || other > sectionLength - first)
                    error = "Enter a length that stays inside this memory section.";
                else
                    last = first + other - 1;
            }
            if (error == nullptr && first / pageSize != last / pageSize)
                error = "The block must be on a single 8 MB page.";

            if (error != nullptr)
            {
                MessageBox::Show(this, error, "Select Block", MessageBoxButtons::OK, MessageBoxIcon::Warning);
                return;
            }
            First = Math::Min(first, last);
            Count = Math::Abs(last - first) + 1;
            DialogResult = System::Windows::Forms::DialogResult::OK;
        }

        TextBox^ AddBox(int y)
        {
            TextBox^ box = gcnew TextBox();
            box->Location = System::Drawing::Point(10, y);
            box->Width = 220;
            box->TextAlign = HorizontalAlignment::Right;
            box->BorderStyle = System::Windows::Forms::BorderStyle::FixedSingle;
            box->TextChanged += gcnew EventHandler(this, &SelectBlockDialog::field_Changed);
            Controls->Add(box);
            return box;
        }

        RadioButton^ AddRadio(Control^ parent, String^ text, int x, int y, int width)
        {
            RadioButton^ radio = gcnew RadioButton();
            radio->Text = text;
            radio->AutoSize = false;
            radio->Size = System::Drawing::Size(width, 20);
            radio->FlatStyle = FlatStyle::Flat;
            radio->Location = System::Drawing::Point(x, y);
            parent->Controls->Add(radio);
            return radio;
        }

        void InitializeComponent()
        {
            SuspendLayout();
            AutoScaleMode = System::Windows::Forms::AutoScaleMode::None;
            ClientSize = System::Drawing::Size(240, 240);

            Label^ startLabel = gcnew Label();
            startLabel->Text = "Start-offset:";
            startLabel->AutoSize = true;
            startLabel->Location = System::Drawing::Point(8, 8);
            Controls->Add(startLabel);
            start_box = AddBox(26);
            end_radio = AddRadio(this, "End-offset:", 10, 54, 110);
            end_box = AddBox(76);
            length_radio = AddRadio(this, "Length:", 10, 104, 110);
            length_box = AddBox(126);
            end_radio->Checked = true;
            end_radio->CheckedChanged += gcnew EventHandler(this, &SelectBlockDialog::mode_Changed);

            // Its own panel, so these radios are a separate group
            Panel^ bases = gcnew Panel();
            bases->Location = System::Drawing::Point(10, 158);
            bases->Size = System::Drawing::Size(220, 32);
            bases->BorderStyle = System::Windows::Forms::BorderStyle::FixedSingle;
            Controls->Add(bases);
            hex_radio = AddRadio(bases, "hex", 12, 6, 56);
            dec_radio = AddRadio(bases, "dec", 84, 6, 56);
            oct_radio = AddRadio(bases, "oct", 156, 6, 56);
            hex_radio->Checked = true;
            hex_radio->CheckedChanged += gcnew EventHandler(this, &SelectBlockDialog::base_Changed);
            dec_radio->CheckedChanged += gcnew EventHandler(this, &SelectBlockDialog::base_Changed);
            oct_radio->CheckedChanged += gcnew EventHandler(this, &SelectBlockDialog::base_Changed);

            Button^ ok = gcnew Button();
            ok->Text = "OK";
            ok->Location = System::Drawing::Point(74, 204);
            ok->Size = System::Drawing::Size(75, 25);
            ok->Click += gcnew EventHandler(this, &SelectBlockDialog::ok_Click);
            Button^ cancel = gcnew Button();
            cancel->Text = "Cancel";
            cancel->Location = System::Drawing::Point(155, 204);
            cancel->Size = System::Drawing::Size(75, 25);
            cancel->DialogResult = System::Windows::Forms::DialogResult::Cancel;
            Controls->Add(ok);
            Controls->Add(cancel);
            AcceptButton = ok;
            CancelButton = cancel;

            Text = "Select block";
            FormBorderStyle = System::Windows::Forms::FormBorderStyle::FixedDialog;
            StartPosition = FormStartPosition::CenterParent;
            MinimizeBox = false;
            MaximizeBox = false;
            ShowInTaskbar = false;
            Theme::Apply(this);
            ResumeLayout(false);
        }
    };
}
