#pragma once

namespace PS4_Cheater
{
    using namespace System::Windows::Forms;
    using System::Drawing::Color;

    // Arctic palette. Change the colors here to adjust every window.
    ref class Theme abstract sealed
    {
    private:
        [System::Runtime::InteropServices::DllImport("dwmapi.dll")]
        static int DwmSetWindowAttribute(System::IntPtr window, int attribute, int% value, int size);

        static void ColorTitleBar(System::Object^ sender, System::EventArgs^)
        {
            Form^ form = safe_cast<Form^>(sender);
            try
            {
                int caption = System::Drawing::ColorTranslator::ToWin32(Frost());
                int text = System::Drawing::ColorTranslator::ToWin32(Navy());
                int border = System::Drawing::ColorTranslator::ToWin32(Glacier());
                DwmSetWindowAttribute(form->Handle, 34, border, 4);
                DwmSetWindowAttribute(form->Handle, 35, caption, 4);
                DwmSetWindowAttribute(form->Handle, 36, text, 4);
            }
            catch (System::DllNotFoundException^) {}
            catch (System::EntryPointNotFoundException^) {}
        }

    public:
        static Color Snow() { return Color::FromArgb(250, 253, 255); }    // lists and inputs
        static Color Ice() { return Color::FromArgb(232, 243, 250); }     // window background
        static Color Frost() { return Color::FromArgb(210, 232, 246); }   // buttons and headers
        static Color Glacier() { return Color::FromArgb(143, 188, 217); } // borders and splitters
        static Color Ocean() { return Color::FromArgb(46, 125, 176); }    // selection
        static Color Navy() { return Color::FromArgb(22, 50, 74); }       // text

        // Colors a control and everything inside it
        static void Apply(Control^ control)
        {
            control->ForeColor = Navy();

            if (Form^ form = dynamic_cast<Form^>(control))
            {
                form->HandleCreated += gcnew System::EventHandler(&Theme::ColorTitleBar);
                if (form->IsHandleCreated) ColorTitleBar(form, System::EventArgs::Empty);
            }

            if (Button^ button = dynamic_cast<Button^>(control))
            {
                button->FlatStyle = FlatStyle::Flat;
                button->BackColor = Frost();
                button->FlatAppearance->BorderColor = Glacier();
                button->FlatAppearance->MouseOverBackColor = Color::FromArgb(188, 221, 243);
                button->FlatAppearance->MouseDownBackColor = Color::FromArgb(160, 207, 238);
            }
            else if (DataGridView^ grid = dynamic_cast<DataGridView^>(control))
            {
                grid->BackgroundColor = Snow();
                grid->GridColor = Frost();
                grid->EnableHeadersVisualStyles = false;
                grid->ColumnHeadersDefaultCellStyle->BackColor = Frost();
                grid->ColumnHeadersDefaultCellStyle->ForeColor = Navy();
                grid->DefaultCellStyle->BackColor = Snow();
                grid->DefaultCellStyle->ForeColor = Navy();
                grid->DefaultCellStyle->SelectionBackColor = Ocean();
                grid->DefaultCellStyle->SelectionForeColor = Color::White;
                return;   // leave the grid's own scroll bars alone
            }
            else if (dynamic_cast<TextBoxBase^>(control) || dynamic_cast<ListBox^>(control)
                || dynamic_cast<ListView^>(control) || dynamic_cast<ComboBox^>(control)
                || dynamic_cast<UpDownBase^>(control))
                control->BackColor = Snow();
            else if (dynamic_cast<SplitContainer^>(control))
                control->BackColor = Glacier();
            else if (dynamic_cast<Form^>(control) || dynamic_cast<Panel^>(control)
                || dynamic_cast<StatusStrip^>(control))
                control->BackColor = Ice();

            for each (Control^ child in control->Controls)
                Apply(child);
        }
    };
}
