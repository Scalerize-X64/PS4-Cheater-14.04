#pragma once
#include "Theme.h"
#include "MemoryHelper.h"

namespace PS4_Cheater
{
    using namespace System;
    using namespace System::Collections::Generic;
    using namespace System::Windows::Forms;
    using namespace System::Globalization;

    public ref class NewAddress : Form
    {
    private:
        MemoryHelper^ helper;
        ProcessManager^ processManager;
        List<TextBox^>^ offsetBoxes = gcnew List<TextBox^>();
        List<Label^>^ offsetLabels = gcnew List<Label^>();
        System::Drawing::Point dragOffset;

        System::ComponentModel::Container^ components;
        TextBox^ address_box;
        TextBox^ value_box;
        TextBox^ description_box;
        ComboBox^ type_box;
        CheckBox^ lock_box;
        CheckBox^ pointer_box;
        Button^ save_btn;
        Button^ cancel_btn;
        Button^ add_offset_btn;
        Button^ del_offset_btn;

    public:
        property UInt64 Address;
        property String^ Value;
        property String^ ValueTypeStr;
        property String^ Descriptioin;
        property bool IsPointer;   // was "Pointer", which is also a type name
        property bool Lock;
        List<long long>^ OffsetList = gcnew List<long long>();

        NewAddress(ProcessManager^ manager)
        {
            InitializeComponent();
            helper = gcnew MemoryHelper(true, 0);
            processManager = manager;
        }

        ~NewAddress() { delete components; }

    private:
        void save_btn_Click(Object^, EventArgs^)
        {
            try
            {
                OffsetList->Clear();
                if (!IsPointer)
                    Address = NumberText::ParseAddress(address_box->Text);
                else
                {
                    if (offsetBoxes->Count == 0)
                        throw gcnew FormatException("Add at least one offset for a pointer.");
                    Address = NumberText::ParseAddress(offsetBoxes[0]->Text);
                    for (int i = 1; i < offsetBoxes->Count; ++i)
                        OffsetList->Add(NumberText::ParseOffset(offsetBoxes[i]->Text));
                }
                Value = value_box->Text;
                ValueTypeStr = type_box->Text;
                Descriptioin = description_box->Text;
                Lock = lock_box->Checked;
                Close();
            }
            catch (Exception^ e)
            {
                // Keep the popup open so the value can be corrected
                DialogResult = System::Windows::Forms::DialogResult::None;
                MessageBox::Show(this, e->Message);
            }
        }

        // Shows Hex values with their 0x prefix
        void value_box_Leave(Object^, EventArgs^)
        {
            if (type_box->Text != CONSTANT::BYTE_HEX_TYPE) return;
            try { value_box->Text = NumberText::Bytes(NumberText::ParseBytes(value_box->Text)); }
            catch (FormatException^) {}
        }

        void Form_Load(Object^, EventArgs^)
        {
            type_box->Items->AddRange(CONSTANT::SEARCH_VALUE_TYPE);
            type_box->SelectedIndex = 2;
        }

        static void SetTop(Control^ control, int y)
        {
            control->Location = System::Drawing::Point(control->Location.X, y);
        }

        void Shift(int dy)
        {
            for each (Control^ c in gcnew array<Control^>{ del_offset_btn, add_offset_btn, save_btn, cancel_btn })
                SetTop(c, c->Location.Y + dy);
            Height += dy;
        }

        void pointer_box_CheckedChanged(Object^, EventArgs^)
        {
            IsPointer = pointer_box->Checked;
            if (IsPointer)
            {
                add_offset_btn->Location = save_btn->Location;
                del_offset_btn->Location = cancel_btn->Location;
                Controls->Add(add_offset_btn);
                Controls->Add(del_offset_btn);
                SetTop(save_btn, 140);
                SetTop(cancel_btn, 140);
                address_box->Enabled = false;
                ClientSize = System::Drawing::Size(ClientSize.Width, 170);
            }
            else
            {
                SetTop(save_btn, 110);
                SetTop(cancel_btn, 110);
                Controls->Remove(del_offset_btn);
                Controls->Remove(add_offset_btn);
                for (int i = 0; i < offsetBoxes->Count; ++i)
                {
                    Controls->Remove(offsetBoxes[i]);
                    Controls->Remove(offsetLabels[i]);
                }
                offsetLabels->Clear();
                offsetBoxes->Clear();
                ClientSize = System::Drawing::Size(ClientSize.Width, 140);
                address_box->Enabled = true;
            }
        }

        void DelOffset_Click(Object^, EventArgs^)
        {
            int last = offsetLabels->Count - 1;
            if (last < 0) return;
            Controls->Remove(offsetBoxes[last]);
            offsetBoxes->RemoveAt(last);
            Controls->Remove(offsetLabels[last]);
            offsetLabels->RemoveAt(last);
            Shift(-30);
        }

        void AddOffset_Click(Object^, EventArgs^)
        {
            TextBox^ box = gcnew TextBox();
            box->Text = offsetBoxes->Count == 0 ? "0x" : "0x0";
            box->Size = add_offset_btn->Size;
            box->Location = add_offset_btn->Location;
            Theme::Apply(box);
            Controls->Add(box);
            offsetBoxes->Add(box);

            Label^ label = gcnew Label();
            label->Size = del_offset_btn->Size;
            label->Location = del_offset_btn->Location;
            Controls->Add(label);
            offsetLabels->Add(label);
            Shift(30);
        }

        void PointerTimer_Tick(Object^, EventArgs^)
        {
            if (!IsPointer) return;
            try
            {
                ScanValueType type = MemoryHelper::GetValueTypeByString(type_box->Text);
                long long base = 0;
                for (int i = 0; i < offsetBoxes->Count; ++i)
                {
                    long long address = NumberText::ParseOffset(offsetBoxes[i]->Text);
                    if (i != offsetBoxes->Count - 1)
                    {
                        base = BitConverter::ToInt64(helper->ReadMemory((UInt64)(address + base), 8), 0);
                        offsetLabels[i]->Text = NumberText::Address((UInt64)base);
                    }
                    else
                    {
                        helper->InitMemoryHandler(type, CompareType::NONE, true);
                        array<Byte>^ data = helper->ReadMemory((UInt64)(address + base), helper->Length);
                        offsetLabels[i]->Text = helper->BytesToString(data);
                    }
                }
            }
            catch (Exception^)
            {
            }
        }

        void cancel_btn_Click(Object^, EventArgs^) { Close(); }

        void Form_MouseDown(Object^, MouseEventArgs^ e)
        {
            if (e->Button != System::Windows::Forms::MouseButtons::Left) return;
            System::Drawing::Point cur = PointToScreen(e->Location);
            dragOffset = System::Drawing::Point(cur.X - Left, cur.Y - Top);
        }

        void Form_MouseMove(Object^, MouseEventArgs^ e)
        {
            if (e->Button != System::Windows::Forms::MouseButtons::Left) return;
            System::Drawing::Point cur = Control::MousePosition;
            Location = System::Drawing::Point(cur.X - dragOffset.X, cur.Y - dragOffset.Y);
        }

        void Place(Control^ control, String^ text, int x, int y, int width, int height, int tab)
        {
            control->Text = text;
            control->Location = System::Drawing::Point(x, y);
            control->Size = System::Drawing::Size(width, height);
            control->TabIndex = tab;
            Controls->Add(control);
        }

        void InitializeComponent()
        {
            components = gcnew System::ComponentModel::Container();
            SuspendLayout();

            Place(gcnew Label(), "Address", 2, 15, 70, 12, 0);
            Place(gcnew Label(), "Type", 2, 42, 70, 12, 2);
            Place(gcnew Label(), "Description", 2, 68, 72, 12, 11);
            Place(gcnew Label(), "Value", 223, 15, 38, 12, 6);

            address_box = gcnew TextBox();
            Place(address_box, "0x", 78, 12, 121, 21, 1);
            type_box = gcnew ComboBox();
            type_box->DropDownStyle = ComboBoxStyle::DropDownList;
            Place(type_box, "", 78, 39, 121, 20, 3);
            value_box = gcnew TextBox();
            Place(value_box, "0", 264, 12, 121, 21, 7);
            value_box->Leave += gcnew EventHandler(this, &NewAddress::value_box_Leave);
            description_box = gcnew TextBox();
            Place(description_box, "", 78, 65, 307, 21, 12);
            lock_box = gcnew CheckBox();
            Place(lock_box, "Lock", 264, 38, 60, 16, 15);
            pointer_box = gcnew CheckBox();
            pointer_box->CheckedChanged += gcnew EventHandler(this, &NewAddress::pointer_box_CheckedChanged);
            Place(pointer_box, "Pointer", 78, 92, 70, 16, 16);

            save_btn = gcnew Button();
            save_btn->DialogResult = System::Windows::Forms::DialogResult::OK;
            save_btn->Click += gcnew EventHandler(this, &NewAddress::save_btn_Click);
            Place(save_btn, "Save", 40, 110, 121, 25, 10);
            cancel_btn = gcnew Button();
            cancel_btn->DialogResult = System::Windows::Forms::DialogResult::Cancel;
            cancel_btn->Click += gcnew EventHandler(this, &NewAddress::cancel_btn_Click);
            Place(cancel_btn, "Close", 240, 110, 123, 25, 13);

            // Handlers are attached once here; the original added them again on every tick of the box
            add_offset_btn = gcnew Button();
            add_offset_btn->Text = "Add Offset";
            add_offset_btn->Size = save_btn->Size;
            add_offset_btn->Click += gcnew EventHandler(this, &NewAddress::AddOffset_Click);
            del_offset_btn = gcnew Button();
            del_offset_btn->Text = "Del Offset";
            del_offset_btn->Size = cancel_btn->Size;
            del_offset_btn->Click += gcnew EventHandler(this, &NewAddress::DelOffset_Click);

            System::Windows::Forms::Timer^ timer = gcnew System::Windows::Forms::Timer(components);
            timer->Interval = 500;
            timer->Tick += gcnew EventHandler(this, &NewAddress::PointerTimer_Tick);
            timer->Enabled = true;

            AcceptButton = save_btn;
            CancelButton = cancel_btn;
            AutoScaleDimensions = System::Drawing::SizeF(6.0f, 12.0f);
            AutoScaleMode = System::Windows::Forms::AutoScaleMode::Font;
            AutoScroll = true;
            ClientSize = System::Drawing::Size(398, 140);
            DoubleBuffered = true;
            // A normal title bar gives the popup a title and lets it be dragged
            FormBorderStyle = System::Windows::Forms::FormBorderStyle::FixedDialog;
            MaximizeBox = false;
            MinimizeBox = false;
            ShowInTaskbar = false;
            StartPosition = FormStartPosition::CenterParent;
            Text = "Add New Cheat";
            TopMost = true;
            Load += gcnew EventHandler(this, &NewAddress::Form_Load);
            MouseDown += gcnew MouseEventHandler(this, &NewAddress::Form_MouseDown);
            MouseMove += gcnew MouseEventHandler(this, &NewAddress::Form_MouseMove);
            Theme::Apply(this);
            Theme::Apply(add_offset_btn);
            Theme::Apply(del_offset_btn);
            ResumeLayout(false);
            PerformLayout();
        }
    };
}
