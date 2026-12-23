#pragma once
#include "HexEditor.h"

namespace PS4_Cheater
{
    using namespace System;
    using namespace System::Collections::Generic;
    using namespace System::Drawing;
    using namespace System::Globalization;
    using namespace System::IO;
    using namespace System::Windows::Forms;
    using namespace libdebug;

    // Binding to the Keystone assembler (lib\keystone.dll, GPLv2)
    ref class Keystone abstract sealed
    {
        [System::Runtime::InteropServices::DllImport("keystone.dll", CallingConvention = System::Runtime::InteropServices::CallingConvention::Cdecl)]
        static int ks_open(int arch, int mode, IntPtr% engine);
        [System::Runtime::InteropServices::DllImport("keystone.dll", CallingConvention = System::Runtime::InteropServices::CallingConvention::Cdecl)]
        static int ks_asm(IntPtr engine, String^ text, UInt64 address, IntPtr% output, IntPtr% size, IntPtr% count);
        [System::Runtime::InteropServices::DllImport("keystone.dll", CallingConvention = System::Runtime::InteropServices::CallingConvention::Cdecl)]
        static void ks_free(IntPtr p);
        [System::Runtime::InteropServices::DllImport("keystone.dll", CallingConvention = System::Runtime::InteropServices::CallingConvention::Cdecl)]
        static int ks_close(IntPtr engine);
    public:
        static array<Byte>^ Assemble(String^ text, UInt64 address)
        {
            IntPtr engine, output, size, count;
            if (ks_open(4, 8, engine) != 0) throw gcnew Exception("Cannot start Keystone.");   // x86, 64-bit
            try
            {
                if (ks_asm(engine, text, address, output, size, count) != 0 || size == IntPtr::Zero)
                    throw gcnew Exception("Could not assemble: " + text);
                array<Byte>^ result = gcnew array<Byte>(size.ToInt32());
                System::Runtime::InteropServices::Marshal::Copy(output, result, 0, result->Length);
                ks_free(output);
                return result;
            }
            finally { ks_close(engine); }
        }
    };

    // One write inside an imported cheat
    ref class PatchPart
    {
    public:
        UInt64 Address; array<Byte>^ Off; array<Byte>^ On;
        bool Absolute;   // address is used as written, not as base + offset
    };

    ref class Patch
    {
    public:
        String^ Name; UInt64 Address; array<Byte>^ Original; array<Byte>^ Patched;
        String^ Asm; bool Keep;   // set for code caves only
        UInt64 Cave;              // chosen cave address, 0 = allocate
        array<Byte>^ CaveOld;     // bytes the cave overwrote
        List<PatchPart^>^ Parts;  // set for cheats loaded from JSON or SHN
        int Skip;                 // cave: leading original bytes replaced, not re-run
        bool Applied;             // written to the game
        UInt64 BuiltAt, BackAt;   // cave address and the address of its return jump
        virtual String^ ToString() override { return String::Format("{0}  @ {1:X}", Name, Address); }
    };

    ref class Breakpoint
    {
    public:
        int Type, Slot; UInt64 Address; int Length;   // Type: 0 execute, 1 write, 2 read/write
        Byte FirstByte;       // execute only: the byte the breakpoint covers with CC
        UInt64 CodeAt;        // instruction listed for it; 0 until a data breakpoint is hit
        UInt64 HitRip;        // data only: RIP at the last hit
        virtual String^ ToString() override
        {
            array<String^>^ n = { "Execute", "Write", "Read/Write" };
            return String::Format("{0}  {1:X}  ({2})", n[Type], Address, Length);
        }
    };

    // A jump drawn beside the listing. From and To are row numbers; To is -1 when
    // the target is not listed, and Up then says which way it lies.
    ref class JumpArrow
    {
    public:
        int From, To, Lane; bool Up;
        property int Low { int get() { return To < 0 ? From : Math::Min(From, To); } }
        property int High { int get() { return To < 0 ? From : Math::Max(From, To); } }
        static int ByLength(JumpArrow^ a, JumpArrow^ b) { return (a->High - a->Low).CompareTo(b->High - b->Low); }
    };

    public ref class DisassemblerForm : Form
    {
        List<JumpArrow^>^ arrows;
        literal int ArrowColumn = 3;
        int pid;
        TextBox^ addressBox; TextBox^ bpBox; ComboBox^ bpType; ComboBox^ bpLength;
        ListView^ code; ListView^ breakpoints; DataGridView^ patches;
        ComboBox^ threads; bool filling;
        // Register tabs, and the values last read for them
        System::Windows::Forms::ContextMenuStrip^ regMenu; DataGridViewCell^ regCell;   // right-clicked register cell
        List<DataGridView^>^ regGrids; Object^ general; Object^ debug; fpregs floats; bool haveFloats;
        // Code cave dialog
        TextBox^ caveBox; TextBox^ caveAt; TextBox^ cavePreview; CheckBox^ caveKeep; Label^ caveFound;
        ListViewItem^ caveItem; int caveSkip; UInt64 caveBase;
        Label^ status;
        Label^ runState; ToolTip^ runTip;   // stopped / running text beside the breakpoint buttons
        bool stopped, pausedHere;
        // Bytes listed on each side of an opened address
        literal int Context = 0x1200;
        UInt64 listStop, readEnd;   // where the listing ends, and the last readable address for it
        // Trainer header, remembered from the last load or export
        String^ gameName; String^ titleId; String^ gameVersion; String^ author; String^ processName;

        // Buttons sit in a grid so rows and columns line up and never wrap.
        // The extra last column soaks up spare width.
        static TableLayoutPanel^ Table(Control^ parent, int columns)
        {
            TableLayoutPanel^ t = gcnew TableLayoutPanel(); t->Dock = DockStyle::Top; t->AutoSize = true;
            t->ColumnCount = columns + 1;
            for (int i = 0; i <= columns; ++i) t->ColumnStyles->Add(gcnew ColumnStyle(SizeType::AutoSize));
            parent->Controls->Add(t); return t;
        }
        static void Place(TableLayoutPanel^ t, Control^ c, int column, int row)
        {
            c->Anchor = AnchorStyles::Left | AnchorStyles::Right;
            t->Controls->Add(c, column, row);
        }
        static void Cell(TableLayoutPanel^ t, String^ text, EventHandler^ click, int column, int row)
        {
            Button^ b = gcnew Button(); b->Text = text; b->Click += click;
            b->MinimumSize = System::Drawing::Size(120, 28);
            Place(t, b, column, row);
        }
        static void Caption(TableLayoutPanel^ t, String^ text, int row)
        {
            Label^ l = gcnew Label(); l->Text = text; l->AutoSize = true; l->Anchor = AnchorStyles::Left;
            t->Controls->Add(l, 0, row);
        }
        static ListView^ Grid(Control^ parent, ... array<String^>^ columns)
        {
            ListView^ v = gcnew ListView(); v->View = View::Details; v->FullRowSelect = true;
            v->Dock = DockStyle::Fill; v->Font = gcnew System::Drawing::Font("Consolas", 9);
            for each (String^ c in columns) v->Columns->Add(c, c == "Instruction" ? 300 : 150);
            parent->Controls->Add(v); return v;
        }
        static DataGridView^ Editor(Control^ parent)
        {
            DataGridView^ g = gcnew DataGridView(); g->Dock = DockStyle::Fill;
            g->AllowUserToAddRows = false; g->AllowUserToDeleteRows = false; g->AllowUserToResizeRows = false;
            g->RowHeadersVisible = false; g->MultiSelect = false;
            g->SelectionMode = DataGridViewSelectionMode::FullRowSelect;
            g->Font = gcnew System::Drawing::Font("Consolas", 9);
            // Stops the header of the selected column lighting up
            g->ColumnHeadersDefaultCellStyle->SelectionBackColor = Theme::Frost();
            g->ColumnHeadersDefaultCellStyle->SelectionForeColor = Theme::Navy();
            parent->Controls->Add(g); return g;
        }
        static void Column(DataGridView^ g, String^ title, int width, bool readOnly)
        {
            DataGridViewTextBoxColumn^ c = gcnew DataGridViewTextBoxColumn();
            c->HeaderText = title; c->Width = width; c->ReadOnly = readOnly;
            c->SortMode = DataGridViewColumnSortMode::NotSortable;
            g->Columns->Add(c);
        }
        static UInt64 Hex(String^ s) { return UInt64::Parse(s->Trim()->Replace("0x", ""), NumberStyles::HexNumber); }
        static array<Byte>^ Bytes(String^ s)
        {
            s = s->Replace(" ", "")->Replace("-", "");
            if (s->Length % 2 != 0) throw gcnew Exception("Odd number of hex digits: " + s);
            array<Byte>^ b = gcnew array<Byte>(s->Length / 2);
            for (int i = 0; i < b->Length; ++i) b[i] = Convert::ToByte(s->Substring(i * 2, 2), 16);
            return b;
        }
        void Fail(Exception^ e) { status->Text = e->Message; }
        MemoryHelper^ Memory() { return gcnew MemoryHelper(false, pid); }

    public:
        property int ProcessId { int get() { return pid; } }
        event EventHandler^ Killed;

        // Used by the search results and cheat list
        void ShowAddress(UInt64 address)
        {
            try
            {
                addressBox->Text = address.ToString("X");
                Disassemble(address);
                bool isCode = false;
                for each (MemoryEntry^ m in MemoryHelper::GetProcessMaps(pid)->entries)
                    if ((m->prot & 4) && address >= m->start && address < m->end) isCode = true;
                if (isCode) return;
                // A value rather than code: set up the breakpoint that finds what writes it
                bpBox->Text = address.ToString("X");
                bpType->SelectedIndex = 1;
                status->Text = "This is data. Click Add on the Breakpoints tab to find the code that writes it.";
            }
            catch (Exception^ e) { Fail(e); }
        }

        DisassemblerForm(int processId)
        {
            pid = processId;
            Text = "Disassembler - process " + pid;
            ClientSize = System::Drawing::Size(1200, 700);

            SplitContainer^ main = gcnew SplitContainer();
            main->Dock = DockStyle::Fill; main->Size = ClientSize; main->SplitterDistance = 610;
            Controls->Add(main);
            status = gcnew Label(); status->Dock = DockStyle::Bottom; status->Text = "Ready";
            Controls->Add(status);

            // Fill controls are added before Top bars so docking does not overlap them
            code = Grid(main->Panel1, "Address", "Bytes", "Instruction", "");
            code->MultiSelect = false; code->HideSelection = false;
            code->Columns[0]->Width = 105; code->Columns[2]->Width = 250; code->Columns[ArrowColumn]->Width = 60;
            // Only the arrow column is drawn by hand; the rest keeps the standard look
            arrows = gcnew List<JumpArrow^>();
            code->OwnerDraw = true;
            code->DrawColumnHeader += gcnew DrawListViewColumnHeaderEventHandler(this, &DisassemblerForm::DrawCodeHeader);
            code->DrawSubItem += gcnew DrawListViewSubItemEventHandler(this, &DisassemblerForm::DrawCodeCell);
            code->SelectedIndexChanged += gcnew EventHandler(this, &DisassemblerForm::RedrawArrows);
            // Without double buffering the arrows flicker while scrolling
            ListView::typeid->GetProperty("DoubleBuffered", System::Reflection::BindingFlags::Instance
                | System::Reflection::BindingFlags::NonPublic)->SetValue(code, true, nullptr);
            System::Windows::Forms::ContextMenuStrip^ menu = gcnew System::Windows::Forms::ContextMenuStrip();
            menu->Items->Add("Assemble...", nullptr, gcnew EventHandler(this, &DisassemblerForm::AssembleHere));
            menu->Items->Add("NOP", nullptr, gcnew EventHandler(this, &DisassemblerForm::NopHere));
            menu->Items->Add("Code cave...", nullptr, gcnew EventHandler(this, &DisassemblerForm::CaveHere));
            menu->Items->Add("Set value to zero", nullptr, gcnew EventHandler(this, &DisassemblerForm::ZeroHere));
            menu->Items->Add(gcnew ToolStripSeparator());
            menu->Items->Add("Break on execute", nullptr, gcnew EventHandler(this, &DisassemblerForm::BreakHere));
            menu->Items->Add("Break on read/write", nullptr, gcnew EventHandler(this, &DisassemblerForm::WatchHere));
            menu->Items->Add(gcnew ToolStripSeparator());
            menu->Items->Add("Copy address", nullptr, gcnew EventHandler(this, &DisassemblerForm::CopyAddress));
            menu->Items->Add("Copy bytes", nullptr, gcnew EventHandler(this, &DisassemblerForm::CopyBytes));
            menu->Items->Add("Copy instruction", nullptr, gcnew EventHandler(this, &DisassemblerForm::CopyInstruction));
            menu->Opening += gcnew System::ComponentModel::CancelEventHandler(this, &DisassemblerForm::NeedsRow);
            code->ContextMenuStrip = menu;

            // Four equal columns, every row filled edge to edge
            TableLayoutPanel^ top = Table(main->Panel1, 4);
            Caption(top, "Address:", 0);
            addressBox = gcnew TextBox(); Place(top, addressBox, 1, 0); top->SetColumnSpan(addressBox, 3);
            Cell(top, "Go", gcnew EventHandler(this, &DisassemblerForm::Go), 4, 0);
            Caption(top, "Debug:", 1);
            Cell(top, "Step Into", gcnew EventHandler(this, &DisassemblerForm::Step), 1, 1);
            Cell(top, "Pause", gcnew EventHandler(this, &DisassemblerForm::PauseGame), 2, 1);
            Cell(top, "Resume", gcnew EventHandler(this, &DisassemblerForm::Continue), 3, 1);
            Cell(top, "Kill", gcnew EventHandler(this, &DisassemblerForm::KillGame), 4, 1);

            SplitContainer^ side = gcnew SplitContainer();
            side->Orientation = Orientation::Horizontal; side->Dock = DockStyle::Fill;
            side->Size = System::Drawing::Size(550, 680); side->SplitterDistance = 290;
            main->Panel2->Controls->Add(side);
            TabControl^ tabs = gcnew TabControl(); tabs->Dock = DockStyle::Fill; side->Panel1->Controls->Add(tabs);
            TabPage^ bpPage = gcnew TabPage("Breakpoints"); TabPage^ trainerPage = gcnew TabPage("Trainer maker");
            tabs->TabPages->Add(bpPage); tabs->TabPages->Add(trainerPage);

            breakpoints = Grid(bpPage, "Type", "Address", "Size", "Hex", "Instruction");
            breakpoints->MultiSelect = false; breakpoints->HideSelection = false;
            breakpoints->Columns[0]->Width = 80; breakpoints->Columns[1]->Width = 100;
            breakpoints->Columns[2]->Width = 40; breakpoints->Columns[3]->Width = 130;
            breakpoints->Columns[4]->Width = 220;
            breakpoints->MouseDoubleClick += gcnew MouseEventHandler(this, &DisassemblerForm::EditBreakpoint);
            System::Windows::Forms::ContextMenuStrip^ bpMenu = gcnew System::Windows::Forms::ContextMenuStrip();
            bpMenu->Items->Add("View in disassembly", nullptr, gcnew EventHandler(this, &DisassemblerForm::ViewBreakpoint));
            bpMenu->Items->Add("Remove", nullptr, gcnew EventHandler(this, &DisassemblerForm::RemoveBreakpoint));
            bpMenu->Opening += gcnew System::ComponentModel::CancelEventHandler(this, &DisassemblerForm::NeedsRow);
            breakpoints->ContextMenuStrip = bpMenu;
            TableLayoutPanel^ bar = Table(bpPage, 4);
            Caption(bar, "Address:", 0);
            bpBox = gcnew TextBox(); Place(bar, bpBox, 1, 0);
            bpType = gcnew ComboBox(); bpType->DropDownStyle = ComboBoxStyle::DropDownList; bpType->Width = 100;
            bpType->Items->AddRange(gcnew array<Object^>{ "Execute", "Write", "Read/Write" }); bpType->SelectedIndex = 0;
            Place(bar, bpType, 2, 0);
            bpLength = gcnew ComboBox(); bpLength->DropDownStyle = ComboBoxStyle::DropDownList; bpLength->Width = 100;
            bpLength->Items->AddRange(gcnew array<Object^>{ "1", "2", "4", "8" }); bpLength->SelectedIndex = 2;
            Place(bar, bpLength, 3, 0);
            Cell(bar, "Add", gcnew EventHandler(this, &DisassemblerForm::AddBreakpoint), 1, 1);
            Cell(bar, "Change", gcnew EventHandler(this, &DisassemblerForm::ChangeBreakpoint), 2, 1);
            Cell(bar, "Remove", gcnew EventHandler(this, &DisassemblerForm::RemoveBreakpoint), 3, 1);
            // Takes the spare width to the right of the buttons, two rows tall so long text wraps
            bar->ColumnStyles[4]->SizeType = SizeType::Percent; bar->ColumnStyles[4]->Width = 100;
            runState = gcnew Label(); runState->AutoSize = false; runState->Dock = DockStyle::Fill;
            runState->TextAlign = ContentAlignment::MiddleLeft;
            bar->Controls->Add(runState, 4, 0); bar->SetRowSpan(runState, 2);
            runTip = gcnew ToolTip();
            breakpoints->SelectedIndexChanged += gcnew EventHandler(this, &DisassemblerForm::PickBreakpoint);

            patches = Editor(trainerPage);
            DataGridViewCheckBoxColumn^ onColumn = gcnew DataGridViewCheckBoxColumn();
            onColumn->HeaderText = "On"; onColumn->Width = 35; onColumn->ReadOnly = true; patches->Columns->Add(onColumn);
            Column(patches, "Name", 120, false); Column(patches, "Address", 90, true);
            Column(patches, "Previous value", 220, true); Column(patches, "New value", 220, true);
            patches->CellContentClick += gcnew DataGridViewCellEventHandler(this, &DisassemblerForm::ClickPatch);
            patches->CellEndEdit += gcnew DataGridViewCellEventHandler(this, &DisassemblerForm::NameEdited);
            TableLayoutPanel^ tbar = Table(trainerPage, 3);
            Cell(tbar, "Load", gcnew EventHandler(this, &DisassemblerForm::Load_), 0, 0);
            Cell(tbar, "Save project", gcnew EventHandler(this, &DisassemblerForm::Save), 1, 0);
            Cell(tbar, "Remove", gcnew EventHandler(this, &DisassemblerForm::RemovePatch), 2, 0);
            Cell(tbar, "Export JSON", gcnew EventHandler(this, &DisassemblerForm::ExportJson), 0, 1);
            Cell(tbar, "Export SHN", gcnew EventHandler(this, &DisassemblerForm::ExportShn), 1, 1);
            Cell(tbar, "Rename", gcnew EventHandler(this, &DisassemblerForm::RenamePatch), 2, 1);

            TabControl^ regTabs = gcnew TabControl(); regTabs->Dock = DockStyle::Fill; side->Panel2->Controls->Add(regTabs);
            BuildRegisterTabs(regTabs);
            TableLayoutPanel^ rbar = Table(side->Panel2, 3);
            Caption(rbar, "Thread:", 0);
            threads = gcnew ComboBox(); threads->DropDownStyle = ComboBoxStyle::DropDownList; Place(rbar, threads, 1, 0);
            threads->SelectedIndexChanged += gcnew EventHandler(this, &DisassemblerForm::PickThread);
            Cell(rbar, "Refresh", gcnew EventHandler(this, &DisassemblerForm::LoadRegisters), 2, 0);
            Shown += gcnew EventHandler(this, &DisassemblerForm::LoadRegisters);
            Theme::Apply(this);
            MemoryHelper::Interrupted += gcnew MemoryHelper::InterruptHandler(this, &DisassemblerForm::OnHit);

            try
            {
                for each (MemoryEntry^ m in MemoryHelper::GetProcessMaps(pid)->entries)
                    if (m->prot & 4) { addressBox->Text = m->start.ToString("X"); break; }
            }
            catch (Exception^ e) { Fail(e); }
        }

    protected:
        virtual void OnFormClosing(FormClosingEventArgs^ e) override
        {
            MemoryHelper::Interrupted -= gcnew MemoryHelper::InterruptHandler(this, &DisassemblerForm::OnHit);
            try
            {
                for each (Breakpoint^ b in Points()) Arm(b, false);
                if (stopped || pausedHere || breakpoints->Items->Count > 0)
                {
                    MemoryHelper::KeepAttached = false;
                    MemoryHelper::Resume(pid);
                }
            }
            catch (Exception^) {}   // console already gone
            MemoryHelper::KeepAttached = false;
            Form::OnFormClosing(e);
        }

    private:
        List<Breakpoint^>^ Points()
        {
            List<Breakpoint^>^ list = gcnew List<Breakpoint^>();
            for each (ListViewItem^ i in breakpoints->Items) list->Add(safe_cast<Breakpoint^>(i->Tag));
            return list;
        }
        Breakpoint^ SelectedPoint()
        {
            return breakpoints->SelectedItems->Count == 0 ? nullptr
                : safe_cast<Breakpoint^>(breakpoints->SelectedItems[0]->Tag);
        }
        // Game memory with the CC of our own execute breakpoints replaced by the real byte
        array<Byte>^ ReadCode(UInt64 address, int length)
        {
            array<Byte>^ data = Memory()->ReadMemory(address, length);
            for each (Breakpoint^ b in Points())
                if (b->Type == 0 && b->Address >= address && b->Address < address + length
                    && data[(int)(b->Address - address)] == 0xCC)
                    data[(int)(b->Address - address)] = b->FirstByte;
            return data;
        }
        // Fills a breakpoint's row from what the game holds now
        void FillPoint(ListViewItem^ row)
        {
            Breakpoint^ b = safe_cast<Breakpoint^>(row->Tag);
            String^ hex = ""; String^ text = "(shown when hit)";
            if (b->CodeAt != 0)
            {
                try
                {
                    array<Byte>^ data = ReadCode(b->CodeAt, 15);
                    int length = 1;
                    text = Capstone::Decode(data, 64, length, b->CodeAt);
                    hex = BitConverter::ToString(data, 0, Math::Max(1, length))->Replace("-", " ");
                }
                catch (Exception^) { text = "?"; }
            }
            row->SubItems[1]->Text = b->Address.ToString("X");
            row->SubItems[2]->Text = b->Length.ToString();
            row->SubItems[3]->Text = hex;
            row->SubItems[4]->Text = text;
        }
        // The instruction that ends at rip: a data breakpoint traps after the access. 0 if unclear.
        UInt64 InstructionBefore(UInt64 rip)
        {
            const int back = 0x100;
            if (rip < back) return 0;
            try
            {
                array<Byte>^ data = gcnew array<Byte>(back + 15);
                Array::Copy(ReadCode(rip - back, back), data, back);
                for (int pos = BestStart(data, back); pos < back;)
                {
                    int length = 1;
                    DecodeAt(data, pos, length);
                    if (pos + length == back) return rip - back + pos;
                    pos += length;
                }
            }
            catch (Exception^) {}
            return 0;
        }
        // Code bytes from low up to readEnd, with spare zeroes so the last row can be decoded
        array<Byte>^ ReadListing(UInt64 low)
        {
            int count = (int)(readEnd - low);
            array<Byte>^ data = gcnew array<Byte>(count + 15);
            array<Byte>^ read = ReadCode(low, count);
            Array::Copy(read, data, count);
            return data;
        }
        static String^ DecodeAt(array<Byte>^ data, int pos, int% length)
        {
            array<Byte>^ one = gcnew array<Byte>(15);
            Array::Copy(data, pos, one, 0, 15);
            length = 1;
            String^ text = Capstone::Decode(one, 64, length, 0);
            if (length < 1) length = 1;
            return text;
        }
        // x86 instructions vary in size, so code cannot be decoded backwards. Try the first 15
        // bytes as starting points and keep the one that reads cleanly up to the target.
        static int BestStart(array<Byte>^ data, int target)
        {
            array<int>^ lengths = gcnew array<int>(target);
            array<bool>^ bad = gcnew array<bool>(target);
            int start = 0, best = Int32::MaxValue;
            for (int s = 0; s < 15 && s < target; ++s)
            {
                int pos = s, errors = 0;
                while (pos < target)
                {
                    if (lengths[pos] == 0)
                    {
                        int length = 1;
                        bad[pos] = DecodeAt(data, pos, length) == "Invalid";
                        lengths[pos] = length;
                    }
                    if (bad[pos]) ++errors;
                    pos += lengths[pos];
                }
                int score = errors + (pos == target ? 0 : 100000);
                if (score < best) { best = score; start = s; }
            }
            return start;
        }
        // Adds rows for data[pos..]. data[0] is at address low. An instruction that would run
        // over the target is shown as single bytes, so the target always begins a row.
        void AddRows(UInt64 low, array<Byte>^ data, int pos, int target)
        {
            int stop = (int)(listStop - low), available = data->Length - 15;
            while (pos < stop)
            {
                int length = 1;
                DecodeAt(data, pos, length);
                array<Byte>^ one = gcnew array<Byte>(15);
                Array::Copy(data, pos, one, 0, 15);
                // Decoded again with the real address, so jump targets read correctly
                String^ text = Capstone::Decode(one, 64, length, low + pos);
                if (length < 1) length = 1;
                if (pos < target && pos + length > target)
                {
                    length = 1;
                    text = "db 0x" + data[pos].ToString("X2");
                }
                if (pos + length > available) break;
                ListViewItem^ item = code->Items->Add((low + pos).ToString("X"));
                item->SubItems->Add(BitConverter::ToString(data, pos, length)->Replace("-", " "));
                item->SubItems->Add(text);
                item->SubItems->Add("");   // jump arrows
                item->Tag = low + pos;
                pos += length;
            }
            FindArrows();
        }
        // Target of a direct jmp, conditional jump or loop. Indirect jumps have none.
        static bool JumpTarget(String^ text, UInt64% target)
        {
            int space = text->IndexOf(' ');
            if (space < 0 || !(text->StartsWith("j") || text->StartsWith("loop"))) return false;
            String^ operand = text->Substring(space + 1)->Trim();
            if (operand->StartsWith("0x"))
                return UInt64::TryParse(operand->Substring(2), NumberStyles::HexNumber, CultureInfo::InvariantCulture, target);
            return UInt64::TryParse(operand, target);
        }
        // Lists the jumps and gives each its own lane so that overlapping lines stay apart
        void FindArrows()
        {
            arrows->Clear();
            Dictionary<UInt64, int>^ rows = gcnew Dictionary<UInt64, int>();
            for (int i = 0; i < code->Items->Count; ++i) rows[safe_cast<UInt64>(code->Items[i]->Tag)] = i;
            for (int i = 0; i < code->Items->Count; ++i)
            {
                UInt64 target = 0;
                if (!JumpTarget(code->Items[i]->SubItems[2]->Text, target)) continue;
                JumpArrow^ a = gcnew JumpArrow();
                a->From = i; a->Up = target < safe_cast<UInt64>(code->Items[i]->Tag);
                if (!rows->TryGetValue(target, a->To)) a->To = -1;
                arrows->Add(a);
            }
            // Short jumps take the inner lanes
            arrows->Sort(gcnew Comparison<JumpArrow^>(&JumpArrow::ByLength));
            int lanes = 1;
            for (int i = 0; i < arrows->Count; ++i)
            {
                JumpArrow^ a = arrows[i];
                HashSet<int>^ used = gcnew HashSet<int>();
                for (int j = 0; j < i; ++j)
                    if (arrows[j]->Low <= a->High && a->Low <= arrows[j]->High) used->Add(arrows[j]->Lane);
                while (used->Contains(a->Lane)) ++a->Lane;
                lanes = Math::Max(lanes, a->Lane + 1);
            }
            code->Columns[ArrowColumn]->Width = Math::Max(40, 18 + lanes * 7);
            code->Invalidate();
        }
        void RedrawArrows(Object^, EventArgs^) { code->Invalidate(); }
        void DrawCodeHeader(Object^, DrawListViewColumnHeaderEventArgs^ e) { e->DrawDefault = true; }
        void DrawCodeCell(Object^, DrawListViewSubItemEventArgs^ e)
        {
            if (e->ColumnIndex != ArrowColumn) { e->DrawDefault = true; return; }
            System::Drawing::Rectangle b = e->Bounds;
            SolidBrush^ back = gcnew SolidBrush(code->BackColor);
            e->Graphics->FillRectangle(back, b);
            delete back;
            System::Drawing::Region^ clip = e->Graphics->Clip;
            e->Graphics->SetClip(b);
            int row = e->ItemIndex, mid = b.Top + b.Height / 2, left = b.Left + 2;
            for each (JumpArrow^ a in arrows)
            {
                if (row < a->Low || row > a->High) continue;
                // The selected instruction's jump is drawn thicker
                Pen^ pen = gcnew Pen(Color::Firebrick, code->Items[a->From]->Selected ? 2.0f : 1.0f);
                int x = b.Left + 10 + a->Lane * 7;
                // Leaving and arriving lines sit at different heights, so one row can have both
                int out_ = mid + 3, in_ = mid - 3;
                if (a->To < 0)
                {
                    int end = a->Up ? b.Top + 1 : b.Bottom - 2, step = a->Up ? 3 : -3;
                    e->Graphics->DrawLine(pen, left, mid, x, mid);
                    e->Graphics->DrawLine(pen, x, mid, x, end);
                    e->Graphics->DrawLine(pen, x, end, x - 3, end + step);
                    e->Graphics->DrawLine(pen, x, end, x + 3, end + step);
                }
                else
                {
                    int top = a->Low == a->From ? out_ : in_, bottom = a->High == a->From ? out_ : in_;
                    e->Graphics->DrawLine(pen, x, row == a->Low ? top : b.Top, x, row == a->High ? bottom : b.Bottom);
                    if (row == a->From) e->Graphics->DrawLine(pen, left, out_, x, out_);
                    if (row == a->To)
                    {
                        e->Graphics->DrawLine(pen, left, in_, x, in_);
                        e->Graphics->DrawLine(pen, left, in_, left + 4, in_ - 3);
                        e->Graphics->DrawLine(pen, left, in_, left + 4, in_ + 3);
                    }
                }
                delete pen;
            }
            e->Graphics->Clip = clip;
        }
        // Lists the code around an address and puts that address in the middle of the view
        void Disassemble(UInt64 address)
        {
            UInt64 before = Context + 15;
            UInt64 low = address > before ? address - before : 0;
            UInt64 high = address + Context, end = high + 15;
            // Stay inside the mapped section, or the read fails at its edges
            ProcessMap^ maps = MemoryHelper::GetProcessMaps(pid);
            if (maps != nullptr)
                for each (MemoryEntry^ m in maps->entries)
                    if (address >= m->start && address < m->end)
                    {
                        if (low < m->start) low = m->start;
                        if (high > m->end) high = m->end;
                        if (end > m->end) end = m->end;
                        break;
                    }
            listStop = high; readEnd = end;
            array<Byte>^ data = ReadListing(low);   // read first: a failure keeps the old listing
            int target = (int)(address - low);
            code->BeginUpdate();
            try
            {
                code->Items->Clear();
                AddRows(low, data, BestStart(data, target), target);
            }
            finally { code->EndUpdate(); }
            Center(RowAt(address));
        }
        void Center(ListViewItem^ row)
        {
            if (row == nullptr) return;
            row->Selected = true; row->Focused = true;
            row->EnsureVisible();
            if (code->TopItem == nullptr) return;
            int header = code->TopItem->Bounds.Top;
            int visible = (code->ClientSize.Height - header) / Math::Max(1, row->Bounds.Height);
            code->TopItem = code->Items[Math::Max(0, row->Index - visible / 2)];
        }
        // Last row at or before the address; rows move when a patch changes instruction lengths
        ListViewItem^ RowAt(UInt64 address)
        {
            ListViewItem^ found = nullptr;
            for each (ListViewItem^ i in code->Items)
                if (safe_cast<UInt64>(i->Tag) <= address) found = i;
            return found;
        }
        // Re-reads the listing without moving the scroll position or selection
        void Reload()
        {
            for each (ListViewItem^ row in breakpoints->Items) FillPoint(row);
            if (code->Items->Count == 0) return;
            UInt64 start = safe_cast<UInt64>(code->Items[0]->Tag);
            UInt64 top = code->TopItem != nullptr ? safe_cast<UInt64>(code->TopItem->Tag) : start;
            UInt64 selected = code->SelectedItems->Count > 0 ? safe_cast<UInt64>(code->SelectedItems[0]->Tag) : 0;
            array<Byte>^ data = ReadListing(start);
            code->BeginUpdate();
            try
            {
                code->Items->Clear();
                AddRows(start, data, 0, -1);
                ListViewItem^ row = selected != 0 ? RowAt(selected) : nullptr;
                if (row != nullptr) { row->Selected = true; row->Focused = true; }
            }
            finally { code->EndUpdate(); }
            ListViewItem^ first = RowAt(top);
            if (first != nullptr) code->TopItem = first;
        }
        void Go(Object^, EventArgs^) { try { Disassemble(Hex(addressBox->Text)); } catch (Exception^ e) { Fail(e); } }

        void Arm(Breakpoint^ b, bool on)
        {
            PS4DBG^ d = MemoryHelper::LockDebugger(pid);
            try
            {
                if (b->Type == 0) d->ChangeBreakpoint(b->Slot, on, b->Address);
                else
                {
                    PS4DBG::WATCHPT_LENGTH len = b->Length == 1 ? PS4DBG::WATCHPT_LENGTH::DBREG_DR7_LEN_1
                        : b->Length == 2 ? PS4DBG::WATCHPT_LENGTH::DBREG_DR7_LEN_2
                        : b->Length == 4 ? PS4DBG::WATCHPT_LENGTH::DBREG_DR7_LEN_4 : PS4DBG::WATCHPT_LENGTH::DBREG_DR7_LEN_8;
                    d->ChangeWatchpoint(b->Slot, on, len, b->Type == 1 ? PS4DBG::WATCHPT_BREAKTYPE::DBREG_DR7_WRONLY
                        : PS4DBG::WATCHPT_BREAKTYPE::DBREG_DR7_RDWR, b->Address);
                }
            }
            finally { MemoryHelper::UnlockDebugger(); }
        }
        void Add(int type, UInt64 address, int length) { Insert(type, address, length, breakpoints->Items->Count); }
        void Insert(int type, UInt64 address, int length, int index)
        {
            if (type != 0 && address % length != 0) throw gcnew Exception("Address must be a multiple of the length.");
            HashSet<int>^ used = gcnew HashSet<int>();
            for each (Breakpoint^ o in Points()) if ((o->Type == 0) == (type == 0)) used->Add(o->Slot);
            int slot = 0;
            while (used->Contains(slot)) ++slot;
            if (slot >= (type == 0 ? 10 : 4)) throw gcnew Exception("No free slot (10 execute, 4 data).");
            Breakpoint^ b = gcnew Breakpoint();
            b->Type = type; b->Slot = slot; b->Address = address; b->Length = type == 0 ? 1 : length;
            // Read before arming, while the instruction is still intact
            if (type == 0) b->FirstByte = ReadCode(address, 1)[0];
            b->CodeAt = type == 0 ? address : 0;
            Arm(b, true);
            MemoryHelper::KeepAttached = true;
            array<String^>^ kinds = { "Execute", "Write", "Read/Write" };
            ListViewItem^ row = gcnew ListViewItem(kinds[type]);
            for (int i = 0; i < 4; ++i) row->SubItems->Add("");
            row->Tag = b;
            breakpoints->Items->Insert(index, row);
            FillPoint(row);
            status->Text = "Breakpoint set.";
        }
        void AddBreakpoint(Object^, EventArgs^)
        {
            try { Add(bpType->SelectedIndex, Hex(bpBox->Text), Int32::Parse(bpLength->Text)); }
            catch (Exception^ e) { Fail(e); }
        }
        void Drop(Breakpoint^ b)
        {
            Arm(b, false);
            for each (ListViewItem^ i in breakpoints->Items)
                if (i->Tag == b) { breakpoints->Items->Remove(i); break; }
        }
        void RemoveBreakpoint(Object^, EventArgs^)
        {
            Breakpoint^ b = SelectedPoint();
            if (b == nullptr) return;
            try { Drop(b); } catch (Exception^ e) { Fail(e); }
        }
        // Execute: the breakpoint itself. Data: the code around the last hit.
        void ViewBreakpoint(Object^, EventArgs^)
        {
            Breakpoint^ b = SelectedPoint();
            if (b == nullptr) return;
            UInt64 at = b->CodeAt != 0 ? b->CodeAt : b->HitRip;
            if (at == 0) { status->Text = "This data breakpoint has not been hit yet."; return; }
            try
            {
                addressBox->Text = at.ToString("X");
                Disassemble(at);
            }
            catch (Exception^ e) { Fail(e); }
        }
        // Greys out a list's menu unless a row is selected
        void NeedsRow(Object^ sender, System::ComponentModel::CancelEventArgs^)
        {
            System::Windows::Forms::ContextMenuStrip^ m = safe_cast<System::Windows::Forms::ContextMenuStrip^>(sender);
            ListView^ list = dynamic_cast<ListView^>(m->SourceControl);
            bool any = list != nullptr && list->SelectedItems->Count > 0;
            for each (ToolStripItem^ item in m->Items) item->Enabled = any;
        }
        // Column: 0 address, 1 bytes, 2 instruction
        void CopyColumn(int column)
        {
            if (code->SelectedItems->Count == 0) return;
            try
            {
                Clipboard::SetText(code->SelectedItems[0]->SubItems[column]->Text);
                status->Text = "Copied " + code->SelectedItems[0]->SubItems[column]->Text;
            }
            catch (Exception^ e) { Fail(e); }
        }
        void CopyAddress(Object^, EventArgs^) { CopyColumn(0); }
        void CopyBytes(Object^, EventArgs^) { CopyColumn(1); }
        void CopyInstruction(Object^, EventArgs^) { CopyColumn(2); }

        void BreakHere(Object^, EventArgs^)
        {
            if (code->SelectedItems->Count == 0) return;
            try { Add(0, safe_cast<UInt64>(code->SelectedItems[0]->Tag), 1); } catch (Exception^ e) { Fail(e); }
        }

        void WatchHere(Object^, EventArgs^)
        {
            if (code->SelectedItems->Count == 0) return;
            try
            {
                UInt64 address = safe_cast<UInt64>(code->SelectedItems[0]->Tag);
                // The size in the Breakpoints tab, reduced until the address is a multiple of it
                int length = Int32::Parse(bpLength->Text);
                while (address % length != 0) length /= 2;
                Add(2, address, length);
            }
            catch (Exception^ e) { Fail(e); }
        }

        void ShowState(String^ text)
        {
            runState->Text = text;
            runTip->SetToolTip(runState, text);
        }
        void Run(bool step)
        {
            try
            {
                pausedHere = false;
                if (!step && breakpoints->Items->Count == 0)
                {
                    // Nothing left to watch, so let go of the game completely
                    MemoryHelper::KeepAttached = false;
                    MemoryHelper::Resume(pid);
                    stopped = false;
                    ShowState("Running.");
                    return;
                }
                PS4DBG^ d = MemoryHelper::LockDebugger(pid);
                try
                {
                    stopped = false;
                    MemoryHelper::Paused = false;
                    ShowState(step ? "Stepping..." : "Running.");
                    if (step) d->SingleStep(); else d->ProcessResume();
                }
                finally { MemoryHelper::UnlockDebugger(); }
            }
            catch (Exception^ e) { Fail(e); }
        }
        void Step(Object^, EventArgs^) { if (stopped) Run(true); else status->Text = "Wait for a breakpoint hit first."; }
        void Continue(Object^, EventArgs^) { Run(false); }
        void PauseGame(Object^, EventArgs^)
        {
            if (stopped) return;   // already halted at a breakpoint, and the state text says so
            try
            {
                MemoryHelper::Pause(pid);
                pausedHere = true;
                ShowState("Paused.");
            }
            catch (Exception^ e) { Fail(e); return; }
            UseRegisters(nullptr, nullptr, true);
        }
        void KillGame(Object^, EventArgs^)
        {
            if (MessageBox::Show(this, "Close the game on the PS4? Unsaved game progress will be lost.", "Kill process",
                MessageBoxButtons::YesNo, MessageBoxIcon::Warning) != System::Windows::Forms::DialogResult::Yes) return;
            try { MemoryHelper::Kill(pid); }
            catch (Exception^ e) { Fail(e); return; }
            stopped = false; pausedHere = false;
            MemoryHelper::Paused = false;
            MemoryHelper::KeepAttached = false;
            breakpoints->Items->Clear();
            filling = true; threads->Items->Clear(); filling = false;
            // Patches went with the process. The entries stay so they can still be saved.
            for each (DataGridViewRow^ row in patches->Rows)
            {
                PatchOf(row)->Applied = false;
                row->Cells[0]->Value = false;
            }
            ShowState("Process killed.");
            Killed(this, EventArgs::Empty);
        }

        // Arrives on libdebug's listener thread
        void OnHit(UInt32 thread, regs r, dbregs d)
        {
            if (IsHandleCreated) BeginInvoke(gcnew MemoryHelper::InterruptHandler(this, &DisassemblerForm::Show_), thread, r, d);
        }
        void Show_(UInt32 thread, regs r, dbregs d)
        {
            stopped = true;
            filling = true;
            if (!threads->Items->Contains(thread)) threads->Items->Add(thread);
            threads->SelectedItem = thread;
            filling = false;
            UseRegisters(nullptr, nullptr, false);
            general = r;   // the values captured at the hit
            ShowRegisters();
            pausedHere = false;
            String^ state = String::Format("Stopped: thread {0}\r\nRIP {1:X}", thread, r.r_rip);
            for each (ListViewItem^ row in breakpoints->Items)
            {
                Breakpoint^ b = safe_cast<Breakpoint^>(row->Tag);
                if (b->Type == 0 || !(d.dr6 & (1ULL << b->Slot))) continue;
                state += "\r\nData hit: " + b->ToString();
                b->HitRip = r.r_rip;
                b->CodeAt = InstructionBefore(r.r_rip);
                FillPoint(row);
            }
            ShowState(state);
            addressBox->Text = r.r_rip.ToString("X");
            Go(nullptr, nullptr);
        }

        // Right click selects the cell under the mouse and offers to copy it
        void AllowCopy(DataGridView^ g)
        {
            g->CellMouseDown += gcnew DataGridViewCellMouseEventHandler(this, &DisassemblerForm::PickRegisterCell);
        }
        void PickRegisterCell(Object^ sender, DataGridViewCellMouseEventArgs^ e)
        {
            if (e->Button != System::Windows::Forms::MouseButtons::Right || e->RowIndex < 0 || e->ColumnIndex < 0) return;
            DataGridView^ g = safe_cast<DataGridView^>(sender);
            DataGridViewCell^ cell = g->Rows[e->RowIndex]->Cells[e->ColumnIndex];
            // Only values are tagged: register names and empty cells get no menu
            if (cell->Tag == nullptr || cell->Value == nullptr || cell->Value->ToString() == "n/a") return;
            regCell = cell;
            g->CurrentCell = regCell;
            regMenu->Show(Control::MousePosition);
        }
        void CopyRegister(Object^, EventArgs^)
        {
            if (regCell == nullptr || regCell->Value == nullptr) return;
            String^ text = regCell->Value->ToString();
            if (text == "") return;
            try { Clipboard::SetText(text); status->Text = "Copied " + text; }
            catch (Exception^ e) { Fail(e); }
        }

        // A grid tab of name / hex / decimal, repeated across when there are more names than rows.
        // Each value cell is tagged "kind:register"; its decimal cell adds "n:" in front.
        DataGridView^ PairGrid(TabControl^ tabs, String^ title, array<String^>^ names, array<String^>^ keys, int rows)
        {
            TabPage^ page = gcnew TabPage(title); tabs->TabPages->Add(page);
            DataGridView^ g = Editor(page);
            g->SelectionMode = DataGridViewSelectionMode::CellSelect;
            g->AutoSizeColumnsMode = DataGridViewAutoSizeColumnsMode::Fill;
            int pairs = (names->Length + rows - 1) / rows;
            for (int i = 0; i < pairs; ++i)
            {
                Column(g, "Reg", 50, true);
                Column(g, "Hex", 100, false);
                Column(g, "Decimal", 100, false);
                g->Columns[i * 3]->AutoSizeMode = DataGridViewAutoSizeColumnMode::AllCells;
            }
            g->Rows->Add(rows);
            for (int i = 0; i < rows * pairs; ++i)
            {
                int row = i % rows, column = i / rows * 3;
                DataGridViewCell^ value = g->Rows[row]->Cells[column + 1];
                DataGridViewCell^ number = g->Rows[row]->Cells[column + 2];
                if (i < names->Length)
                {
                    g->Rows[row]->Cells[column]->Value = names[i];
                    value->Tag = keys[i];
                    number->Tag = "n:" + keys[i];
                }
                else { value->ReadOnly = true; number->ReadOnly = true; }
            }
            // The x87 registers are floating point; their decimal form is for reading only
            for each (DataGridViewRow^ row in g->Rows)
                for each (DataGridViewCell^ cell in row->Cells)
                    if (cell->Tag != nullptr && safe_cast<String^>(cell->Tag)->StartsWith("n:s:")) cell->ReadOnly = true;
            g->CellEndEdit += gcnew DataGridViewCellEventHandler(this, &DisassemblerForm::EditRegister);
            AllowCopy(g);
            regGrids->Add(g);
            return g;
        }
        void BuildRegisterTabs(TabControl^ tabs)
        {
            regGrids = gcnew List<DataGridView^>();
            regMenu = gcnew System::Windows::Forms::ContextMenuStrip();
            regMenu->Items->Add("Copy", nullptr, gcnew EventHandler(this, &DisassemblerForm::CopyRegister));
            PairGrid(tabs, "General",
                gcnew array<String^>{ "RAX", "RBX", "RCX", "RDX", "RSI", "RDI", "RBP", "RSP", "RIP", "RFLAGS",
                    "R8", "R9", "R10", "R11", "R12", "R13", "R14", "R15" },
                gcnew array<String^>{ "g:rax", "g:rbx", "g:rcx", "g:rdx", "g:rsi", "g:rdi", "g:rbp", "g:rsp", "g:rip", "g:rflags",
                    "g:r8", "g:r9", "g:r10", "g:r11", "g:r12", "g:r13", "g:r14", "g:r15" }, 10);

            TabPage^ page = gcnew TabPage("XMM / YMM"); tabs->TabPages->Add(page);
            DataGridView^ x = Editor(page);
            x->SelectionMode = DataGridViewSelectionMode::CellSelect;
            Column(x, "Register", 70, true); Column(x, "Floats (x, y, z, w)", 220, false);
            Column(x, "XMM (128-bit hex)", 240, false); Column(x, "YMM upper half", 240, false);
            for (int i = 0; i < 16; ++i)
            {
                x->Rows->Add();
                x->Rows[i]->Cells[0]->Value = "XMM" + i.ToString();
                x->Rows[i]->Cells[1]->Tag = "f:" + i.ToString();
                x->Rows[i]->Cells[2]->Tag = "x:" + i.ToString();
                x->Rows[i]->Cells[3]->Tag = "y:" + i.ToString();
            }
            x->CellEndEdit += gcnew DataGridViewCellEventHandler(this, &DisassemblerForm::EditRegister);
            AllowCopy(x);
            regGrids->Add(x);

            PairGrid(tabs, "FPU / MMX",
                gcnew array<String^>{ "ST0", "ST1", "ST2", "ST3", "ST4", "ST5", "ST6", "ST7",
                    "CW", "SW", "TW", "OPCODE", "FPU RIP", "FPU RDP", "MXCSR", "MXCSR MASK" },
                gcnew array<String^>{ "s:0", "s:1", "s:2", "s:3", "s:4", "s:5", "s:6", "s:7",
                    "e:en_cw", "e:en_sw", "e:en_tw", "e:en_opcode", "e:en_rip", "e:en_rdp", "e:en_mxcsr", "e:en_mxcsr_mask" }, 16);

            PairGrid(tabs, "Segment / Debug",
                gcnew array<String^>{ "CS", "SS", "DS", "ES", "FS", "GS", "ERR", "TRAPNO",
                    "DR0", "DR1", "DR2", "DR3", "DR4", "DR5", "DR6", "DR7" },
                gcnew array<String^>{ "g:cs", "g:ss", "g:ds", "g:es", "g:fs", "g:gs", "g:err", "g:trapno",
                    "d:dr0", "d:dr1", "d:dr2", "d:dr3", "d:dr4", "d:dr5", "d:dr6", "d:dr7" }, 8);
        }
        static String^ Number(Object^ source, String^ field)
        {
            System::Reflection::FieldInfo^ f = source->GetType()->GetField(field);
            int digits = System::Runtime::InteropServices::Marshal::SizeOf(f->FieldType) * 2;
            return Convert::ToUInt64(f->GetValue(source)).ToString(String::Format("X{0}", digits));
        }
        static void SetNumber(Object^ target, String^ field, String^ text)
        {
            System::Reflection::FieldInfo^ f = target->GetType()->GetField(field);
            f->SetValue(target, Convert::ChangeType(Hex(text), f->FieldType));
        }
        // Wide registers are shown as one number, most significant byte first
        static String^ Wide(array<Byte>^ b)
        {
            array<Byte>^ copy = safe_cast<array<Byte>^>(b->Clone());
            Array::Reverse(copy);
            return BitConverter::ToString(copy)->Replace("-", "");
        }
        static array<Byte>^ FromWide(String^ text, int size)
        {
            text = text->Replace(" ", "")->Replace("0x", "");
            if (text->Length > size * 2) throw gcnew Exception("Too many digits for this register.");
            array<Byte>^ b = Bytes(text->PadLeft(size * 2, '0'));
            Array::Reverse(b);
            return b;
        }
        // 20 hex digits of an x87 value: sign and exponent, then a 64-bit mantissa
        static String^ Extended(String^ hex)
        {
            int top = Int32::Parse(hex->Substring(0, 4), NumberStyles::HexNumber);
            UInt64 mantissa = UInt64::Parse(hex->Substring(4), NumberStyles::HexNumber);
            int exponent = top & 0x7FFF;
            double value;
            if (exponent == 0x7FFF)
                value = (mantissa << 1) != 0 ? Double::NaN : Double::PositiveInfinity;
            else
                value = (double)mantissa * Math::Pow(2.0, (exponent == 0 ? 1 : exponent) - 16383 - 63);
            if (top & 0x8000) value = -value;
            return value.ToString("G15", CultureInfo::InvariantCulture);
        }
        // Signed, at the register's own width: FFFFFFFF in a 32-bit register reads -1
        static String^ Signed(String^ hex)
        {
            UInt64 value = UInt64::Parse(hex, NumberStyles::HexNumber);
            int bits = hex->Length * 4;
            if (bits < 64 && (value & (1ULL << (bits - 1)))) value |= UInt64::MaxValue << bits;
            return ((Int64)value).ToString(CultureInfo::InvariantCulture);
        }
        // Typed decimal, signed or unsigned, back to hex of the register's width
        static String^ FromDecimal(String^ text, int digits)
        {
            UInt64 mask = digits >= 16 ? UInt64::MaxValue : (1ULL << (digits * 4)) - 1;
            text = text->Trim();
            UInt64 value;
            if (text->StartsWith("-"))
            {
                Int64 negative = Int64::Parse(text, CultureInfo::InvariantCulture);
                if (negative < -(Int64)(mask >> 1) - 1) throw gcnew Exception("Number is too small for this register.");
                value = (UInt64)negative & mask;
            }
            else
            {
                value = UInt64::Parse(text, CultureInfo::InvariantCulture);
                if (value > mask) throw gcnew Exception("Number is too large for this register.");
            }
            return value.ToString("X");
        }
        String^ ReadKey(String^ key)
        {
            if (key[0] == 'n')
            {
                String^ hex = ReadKey(key->Substring(2));
                if (hex == "n/a") return hex;
                return key[2] == 's' ? Extended(hex) : Signed(hex);
            }
            String^ name = key->Substring(2);
            if (key[0] == 'g') return general == nullptr ? gcnew String("n/a") : Number(general, "r_" + name);
            if (key[0] == 'd') return debug == nullptr ? gcnew String("n/a") : Number(debug, name);
            if (!haveFloats) return "n/a";
            if (key[0] == 'e') { Object^ env = floats.svn_env; return Number(env, name); }
            int i = Int32::Parse(name);
            if (key[0] == 's') return Wide(floats.sv_fp[i].fp_bytes);
            if (key[0] == 'x') return Wide(floats.sv_xmm[i].xmm_bytes);
            if (key[0] == 'y') return Wide(floats.sv_xstate.sx_ymm[i].ymm_bytes);
            array<String^>^ lanes = gcnew array<String^>(4);
            for (int n = 0; n < 4; ++n)
                lanes[n] = BitConverter::ToSingle(floats.sv_xmm[i].xmm_bytes, n * 4).ToString("G7", CultureInfo::InvariantCulture);
            return String::Join(", ", lanes);
        }
        void WriteKey(PS4DBG^ d, UInt32 thread, String^ key, String^ text)
        {
            if (key[0] == 'n')
            {
                key = key->Substring(2);
                String^ current = ReadKey(key);
                if (current == "n/a") throw gcnew Exception("Read the registers first.");
                text = FromDecimal(text, current->Length);
            }
            String^ name = key->Substring(2);
            if (key[0] == 'g')
            {
                Object^ r = d->GetRegisters(thread);
                SetNumber(r, "r_" + name, text);
                d->SetRegisters(thread, safe_cast<regs>(r));
                return;
            }
            if (key[0] == 'd')
            {
                Object^ r = d->GetDebugRegisters(thread);
                SetNumber(r, name, text);
                d->SetDebugRegisters(thread, safe_cast<dbregs>(r));
                return;
            }
            fpregs f = d->GetFloatRegisters(thread);
            if (key[0] == 'e')
            {
                Object^ env = f.svn_env;
                SetNumber(env, name, text);
                f.svn_env = safe_cast<envxmm>(env);
            }
            else
            {
                int i = Int32::Parse(name);
                if (key[0] == 's') f.sv_fp[i].fp_bytes = FromWide(text, 10);
                else if (key[0] == 'x') f.sv_xmm[i].xmm_bytes = FromWide(text, 16);
                else if (key[0] == 'y') f.sv_xstate.sx_ymm[i].ymm_bytes = FromWide(text, 16);
                else
                {
                    array<String^>^ lanes = text->Split(',');
                    if (lanes->Length != 4) throw gcnew Exception("Enter four numbers separated by commas.");
                    for (int n = 0; n < 4; ++n)
                        Array::Copy(BitConverter::GetBytes(Single::Parse(lanes[n]->Trim(), CultureInfo::InvariantCulture)),
                            0, f.sv_xmm[i].xmm_bytes, n * 4, 4);
                }
            }
            d->SetFloatRegisters(thread, f);
        }
        void ShowRegisters()
        {
            for each (DataGridView^ g in regGrids)
                for each (DataGridViewRow^ row in g->Rows)
                    for each (DataGridViewCell^ cell in row->Cells)
                        if (cell->Tag != nullptr) cell->Value = ReadKey(safe_cast<String^>(cell->Tag));
        }
        // Reads the selected thread's registers, writing one first if a key is given.
        // The game is halted only for the moment this takes.
        void UseRegisters(String^ key, String^ text, bool relist)
        {
            bool halted = stopped || MemoryHelper::Paused;
            try
            {
                PS4DBG^ d = MemoryHelper::LockDebugger(pid);
                try
                {
                    halted = stopped || MemoryHelper::Paused;
                    if (!halted) d->ProcessStop();
                    if (relist)
                    {
                        filling = true;
                        Object^ chosen = threads->SelectedItem;
                        threads->Items->Clear();
                        for each (UInt32 id in d->GetThreadList()) threads->Items->Add(id);
                        if (chosen != nullptr && threads->Items->Contains(chosen)) threads->SelectedItem = chosen;
                        else if (threads->Items->Count > 0) threads->SelectedIndex = 0;
                        filling = false;
                    }
                    if (threads->SelectedItem == nullptr) throw gcnew Exception("The game reported no threads.");
                    UInt32 thread = safe_cast<UInt32>(threads->SelectedItem);
                    if (key != nullptr) { WriteKey(d, thread, key, text); status->Text = "Register written."; }
                    general = d->GetRegisters(thread);
                    // Float and debug registers are optional: a failure only blanks their tabs
                    try { floats = d->GetFloatRegisters(thread); haveFloats = true; } catch (Exception^) { haveFloats = false; }
                    try { debug = d->GetDebugRegisters(thread); } catch (Exception^) { debug = nullptr; }
                    ShowRegisters();
                }
                finally
                {
                    filling = false;
                    MemoryHelper::UnlockDebugger();
                    if (!halted) MemoryHelper::Resume(pid);
                }
            }
            catch (Exception^ e) { Fail(e); }
        }
        void LoadRegisters(Object^, EventArgs^) { UseRegisters(nullptr, nullptr, true); }
        void PickThread(Object^, EventArgs^) { if (!filling) UseRegisters(nullptr, nullptr, false); }
        void EditRegister(Object^ sender, DataGridViewCellEventArgs^ e)
        {
            DataGridViewCell^ cell = safe_cast<DataGridView^>(sender)->Rows[e->RowIndex]->Cells[e->ColumnIndex];
            if (cell->Tag == nullptr) return;
            String^ text = cell->Value == nullptr ? gcnew String("") : cell->Value->ToString();
            String^ key = safe_cast<String^>(cell->Tag);
            if (text == ReadKey(key)) return;   // nothing changed
            UseRegisters(key, text, false);
            cell->Value = ReadKey(key);         // shows what the console really holds
        }

        void PickBreakpoint(Object^, EventArgs^)
        {
            Breakpoint^ b = SelectedPoint();
            if (b == nullptr) return;
            bpBox->Text = b->Address.ToString("X");
            bpType->SelectedIndex = b->Type;
            bpLength->Text = b->Length.ToString();
        }
        // Replaces a breakpoint in place; the old one comes back if the new one is refused
        void Rearm(Breakpoint^ old, int type, UInt64 address, int length)
        {
            int index = 0;
            while (breakpoints->Items[index]->Tag != old) ++index;
            Drop(old);
            bool done = false;
            try { Insert(type, address, length, index); done = true; }
            finally
            {
                if (!done) Insert(old->Type, old->Address, old->Length, index);
                ListViewItem^ row = breakpoints->Items[index];
                Breakpoint^ b = safe_cast<Breakpoint^>(row->Tag);
                // What a data breakpoint caught stays listed while it watches the same address
                if (b->Type != 0 && old->Type != 0 && b->Address == old->Address)
                {
                    b->CodeAt = old->CodeAt; b->HitRip = old->HitRip;
                    FillPoint(row);
                }
                row->Selected = true;
            }
        }
        // Re-arms the selected entry with the type and size in the boxes
        void ChangeBreakpoint(Object^, EventArgs^)
        {
            Breakpoint^ old = SelectedPoint();
            if (old == nullptr) { status->Text = "Select a breakpoint first."; return; }
            try { Rearm(old, bpType->SelectedIndex, old->Address, Int32::Parse(bpLength->Text)); }
            catch (Exception^ e) { Fail(e); }
        }
        // Double click: Address, Size, Hex and Instruction open a box to change them
        void EditBreakpoint(Object^, MouseEventArgs^ e)
        {
            ListViewHitTestInfo^ hit = breakpoints->HitTest(e->Location);
            if (hit->Item == nullptr || hit->SubItem == nullptr) return;
            int column = hit->Item->SubItems->IndexOf(hit->SubItem);
            if (column == 0) { ViewBreakpoint(nullptr, nullptr); return; }
            Breakpoint^ b = safe_cast<Breakpoint^>(hit->Item->Tag);
            try
            {
                if (column == 2 && b->Type == 0)
                    throw gcnew Exception("An execute breakpoint always covers 1 byte. Size applies to data breakpoints.");
                if (column >= 3 && b->CodeAt == 0)
                    throw gcnew Exception("No instruction yet: this breakpoint has to be hit first.");
                array<String^>^ titles = { "Type", "Address", "Size (1, 2, 4 or 8)", "Hex", "Instruction" };
                String^ before = hit->SubItem->Text;
                String^ text = Ask("Change " + titles[column], before);
                if (String::IsNullOrEmpty(text) || text == before) return;
                if (column == 1) Rearm(b, b->Type, Hex(text), b->Length);
                else if (column == 2)
                {
                    int length = Int32::Parse(text);
                    if (length != 1 && length != 2 && length != 4 && length != 8) throw gcnew Exception("Size must be 1, 2, 4 or 8.");
                    Rearm(b, b->Type, b->Address, length);
                }
                else if (column == 3) PatchInstruction(b->CodeAt, "Edit " + b->CodeAt.ToString("X"), Bytes(text));
                else PatchInstruction(b->CodeAt, text, Keystone::Assemble(text, b->CodeAt));
            }
            catch (Exception^ ex) { MessageBox::Show(this, ex->Message, "Breakpoint"); }
        }
        // Writes new bytes over one instruction and records it in the trainer list.
        // Execute breakpoints on it are lifted for the write and put back afterwards.
        void PatchInstruction(UInt64 address, String^ name, array<Byte>^ bytes)
        {
            int room = 1;
            array<Byte>^ now = ReadCode(address, 15);
            Capstone::Decode(now, 64, room, address);
            room = Math::Max(1, room);
            if (bytes->Length == 0) throw gcnew Exception("Enter at least one byte.");
            if (bytes->Length > room)
                throw gcnew Exception(String::Format("Needs {0} bytes, only {1} here. Use Code cave.", bytes->Length, room));

            // Editing the same spot again updates its entry, so the true original is kept
            DataGridViewRow^ row = nullptr;
            for each (DataGridViewRow^ r in patches->Rows)
            {
                Patch^ o = PatchOf(r);
                if (o->Applied && o->Parts == nullptr && o->Asm == nullptr && o->Address == address
                    && o->Original->Length >= room) row = r;
            }
            int size = row != nullptr ? PatchOf(row)->Original->Length : room;
            array<Byte>^ padded = gcnew array<Byte>(size);
            for (int i = 0; i < size; ++i) padded[i] = i < bytes->Length ? bytes[i] : 0x90;

            List<Breakpoint^>^ lifted = gcnew List<Breakpoint^>();
            for each (Breakpoint^ b in Points())
                if (b->Type == 0 && b->Address >= address && b->Address < address + size) lifted->Add(b);
            try
            {
                for each (Breakpoint^ b in lifted) Arm(b, false);
                bool added = row == nullptr;
                if (added)
                {
                    Patch^ p = gcnew Patch();
                    p->Name = name; p->Address = address;
                    p->Original = gcnew array<Byte>(size);
                    Array::Copy(Memory()->ReadMemory(address, size), p->Original, size);
                    p->Patched = padded;
                    row = AddRow(p);
                }
                else
                {
                    if (!SetPatch(PatchOf(row), false)) throw gcnew Exception(status->Text);
                    PatchOf(row)->Patched = padded;
                }
                if (!SetPatch(PatchOf(row), true))
                {
                    String^ why = status->Text;
                    if (added) patches->Rows->Remove(row); else FillRow(row);
                    throw gcnew Exception(why);
                }
                FillRow(row);
            }
            finally
            {
                for each (Breakpoint^ b in lifted)
                {
                    b->FirstByte = Memory()->ReadMemory(b->Address, 1)[0];
                    Arm(b, true);
                }
            }
            Reload();
        }

        static String^ Ask(String^ title, String^ text)
        {
            Form^ f = gcnew Form(); f->Text = title; f->ClientSize = System::Drawing::Size(420, 60);
            f->StartPosition = FormStartPosition::CenterParent;
            f->MinimizeBox = false; f->MaximizeBox = false;
            TextBox^ box = gcnew TextBox(); box->Text = text; box->Dock = DockStyle::Top;
            box->Font = gcnew System::Drawing::Font("Consolas", 10);
            f->Controls->Add(box);
            Button^ ok = gcnew Button(); ok->Text = "OK"; ok->Dock = DockStyle::Bottom;
            ok->DialogResult = System::Windows::Forms::DialogResult::OK; f->Controls->Add(ok);
            f->AcceptButton = ok;
            Theme::Apply(f);
            if (f->ShowDialog() != System::Windows::Forms::DialogResult::OK) return nullptr;
            return box->Text->Trim();
        }

        ListViewItem^ Selected()
        {
            if (code->SelectedItems->Count == 0) throw gcnew Exception("Select an instruction first.");
            return code->SelectedItems[0];
        }
        void CheckNoBreakpoint(UInt64 address, int length)
        {
            for each (Breakpoint^ b in Points())
                if (b->Type == 0 && b->Address >= address && b->Address < address + length)
                    throw gcnew Exception("Remove the execute breakpoint in this range first.");
        }
        static Patch^ PatchOf(DataGridViewRow^ row) { return safe_cast<Patch^>(row->Tag); }
        List<Patch^>^ Patches()
        {
            List<Patch^>^ list = gcnew List<Patch^>();
            for each (DataGridViewRow^ row in patches->Rows) list->Add(PatchOf(row));
            return list;
        }
        // Instructions followed by the raw bytes
        static String^ Describe(array<Byte>^ b, UInt64 address)
        {
            if (b == nullptr || b->Length == 0) return "";
            bool empty = true;
            for each (Byte v in b) if (v != 0 && v != 0xCC) empty = false;
            if (empty) return String::Format("empty ({0} bytes)", b->Length);
            List<String^>^ text = gcnew List<String^>();
            for (int pos = 0; pos < b->Length && text->Count < 8;)
            {
                array<Byte>^ one = gcnew array<Byte>(15);
                Array::Copy(b, pos, one, 0, Math::Min(15, b->Length - pos));
                int length = 1;
                text->Add(Capstone::Decode(one, 64, length, address + pos));
                pos += Math::Max(1, length);
            }
            return String::Join("; ", text) + "  [" + BitConverter::ToString(b) + "]";
        }
        void FillRow(DataGridViewRow^ row)
        {
            Patch^ p = PatchOf(row);
            String^ before; String^ after;
            if (p->Parts != nullptr)
            {
                List<String^>^ off = gcnew List<String^>(); List<String^>^ on = gcnew List<String^>();
                for each (PatchPart^ w in p->Parts) { off->Add(Describe(w->Off, w->Address)); on->Add(Describe(w->On, w->Address)); }
                before = String::Join(" | ", off); after = String::Join(" | ", on);
            }
            else
            {
                before = Describe(p->Original, p->Address);
                if (p->Asm == nullptr) after = Describe(p->Patched, p->Address);
                else
                {
                    after = "cave: " + p->Asm;
                    if (p->Keep && p->Original->Length > p->Skip) after += " + original";
                    if (p->BuiltAt != 0)
                        after = String::Format("jmp {0:X} > {1}; jmp {2:X}", p->BuiltAt, after, p->Address + p->Original->Length);
                }
            }
            row->Cells[0]->Value = p->Applied;
            row->Cells[1]->Value = p->Name;
            row->Cells[2]->Value = p->Address.ToString("X");
            row->Cells[3]->Value = before; row->Cells[3]->ToolTipText = before;
            row->Cells[4]->Value = after; row->Cells[4]->ToolTipText = after;
        }
        DataGridViewRow^ AddRow(Patch^ p)
        {
            DataGridViewRow^ row = patches->Rows[patches->Rows->Add()];
            row->Tag = p; FillRow(row);
            return row;
        }
        // Adds the patch to the trainer and applies it
        void Apply(Patch^ p)
        {
            DataGridViewRow^ row = AddRow(p);
            SetPatch(p, true);
            FillRow(row);
            Reload();
        }
        void ClickPatch(Object^, DataGridViewCellEventArgs^ e)
        {
            if (e->RowIndex < 0 || e->ColumnIndex != 0) return;
            DataGridViewRow^ row = patches->Rows[e->RowIndex];
            Patch^ p = PatchOf(row);
            SetPatch(p, !p->Applied);
            FillRow(row);
            try { Reload(); } catch (Exception^ ex) { Fail(ex); }
        }
        void RenamePatch(Object^, EventArgs^)
        {
            if (patches->CurrentRow == nullptr) { status->Text = "Select a trainer entry first."; return; }
            patches->CurrentCell = patches->CurrentRow->Cells[1];
            patches->Focus();
            patches->BeginEdit(true);
        }
        // The typed name is what project files, JSON and SHN carry. An empty one is refused.
        void NameEdited(Object^, DataGridViewCellEventArgs^ e)
        {
            if (e->RowIndex < 0 || e->ColumnIndex != 1) return;
            DataGridViewRow^ row = patches->Rows[e->RowIndex];
            Object^ value = row->Cells[1]->Value;
            String^ name = value == nullptr ? gcnew String("") : value->ToString()->Replace("\t", " ")->Trim();
            if (name != "") PatchOf(row)->Name = name;
            row->Cells[1]->Value = PatchOf(row)->Name;
        }
        // Replaces one instruction, padding with NOPs
        void Write(String^ name, ListViewItem^ item, array<Byte>^ bytes)
        {
            Patch^ p = gcnew Patch();
            p->Name = name; p->Address = safe_cast<UInt64>(item->Tag);
            p->Original = Bytes(item->SubItems[1]->Text);
            CheckNoBreakpoint(p->Address, p->Original->Length);
            if (bytes->Length > p->Original->Length)
                throw gcnew Exception(String::Format("Needs {0} bytes, only {1} here. Use Code cave.", bytes->Length, p->Original->Length));
            p->Patched = gcnew array<Byte>(p->Original->Length);
            for (int i = 0; i < p->Patched->Length; ++i) p->Patched[i] = i < bytes->Length ? bytes[i] : 0x90;
            Apply(p);
        }
        void NopHere(Object^, EventArgs^)
        {
            try
            {
                ListViewItem^ item = Selected();
                Write("NOP " + item->SubItems[2]->Text, item, gcnew array<Byte>(0));
            }
            catch (Exception^ e) { Fail(e); }
        }
        void AssembleHere(Object^, EventArgs^)
        {
            try
            {
                ListViewItem^ item = Selected();
                String^ text = Ask("Assemble", item->SubItems[2]->Text);
                if (String::IsNullOrEmpty(text)) return;
                Write(text, item, Keystone::Assemble(text, safe_cast<UInt64>(item->Tag)));
            }
            catch (Exception^ e) { Fail(e); }
        }
        // Takes whole instructions until the jump fits. The first skip bytes are dropped.
        Patch^ PlanCave(ListViewItem^ item, String^ text, bool keep, int skip, UInt64 cave)
        {
            Patch^ p = gcnew Patch();
            p->Address = safe_cast<UInt64>(item->Tag); p->Asm = text; p->Keep = keep; p->Skip = skip; p->Cave = cave;
            // 5 bytes are enough for a nearby cave, otherwise the jump takes 14
            int need = p->Cave != 0 && Near(p->Address, p->Cave) ? 5 : 14;
            List<Byte>^ original = gcnew List<Byte>();
            for (int i = item->Index; original->Count < need; ++i)
            {
                if (i >= code->Items->Count) throw gcnew Exception("Too close to the end of the listing.");
                String^ ins = code->Items[i]->SubItems[2]->Text;
                // These depend on their own address and would break if moved
                if (p->Keep && original->Count >= skip
                    && (ins->Contains("rip") || ins->StartsWith("j") || ins->StartsWith("call") || ins->StartsWith("loop")))
                    throw gcnew Exception("Cannot move '" + ins + "'. Pick another spot or untick keeping originals.");
                original->AddRange(Bytes(code->Items[i]->SubItems[1]->Text));
            }
            p->Original = original->ToArray();
            return p;
        }
        static UInt64 CaveOffset(String^ where, UInt64 base_)
        {
            if (where == "") return 0;
            return where->StartsWith("+") ? base_ + Hex(where->Substring(1)) : Hex(where);
        }
        void MakeCave(ListViewItem^ item, String^ name, String^ text, bool keep, int skip, String^ where)
        {
            Patch^ p = PlanCave(item, text, keep, skip, CaveOffset(where, caveBase));
            p->Name = name;
            CheckNoBreakpoint(p->Address, p->Original->Length);
            Apply(p);
        }
        String^ CaveText() { return caveBox->Text->Trim()->Replace("\r\n", "; "); }
        // Lists the jump into the cave and the jump back, as they will be written
        void PreviewCave(Object^, EventArgs^)
        {
            try
            {
                Patch^ p = PlanCave(caveItem, CaveText(), caveKeep->Checked, caveSkip,
                    CaveOffset(caveAt->Text->Trim(), caveBase));
                UInt64 back = p->Address + p->Original->Length;
                List<String^>^ lines = gcnew List<String^>();
                if (p->Cave == 0)
                {
                    lines->Add(String::Format("TO    {0:X}:  jmp  ->  new memory (address chosen on OK)", p->Address));
                    lines->Add(String::Format("BACK  end of cave:  jmp  ->  {0:X}", back));
                    lines->Add("Pick a cave offset to see exact addresses and bytes.");
                }
                else
                {
                    array<Byte>^ to = Jump(p->Address, p->Cave);
                    lines->Add(String::Format("TO    {0:X}:  jmp {1:X}", p->Address, p->Cave));
                    lines->Add("      " + BitConverter::ToString(to)
                        + String::Format("  + {0} NOP", p->Original->Length - to->Length));
                    try
                    {
                        array<Byte>^ body = CaveBody(p, p->Cave);
                        int size = Near(p->Cave + body->Length, back) ? 5 : 14;
                        UInt64 from = p->Cave + body->Length - size;
                        lines->Add(String::Format("BACK  {0:X}:  jmp {1:X}", from, back));
                        lines->Add("      " + BitConverter::ToString(body, body->Length - size));
                    }
                    catch (Exception^ e) { lines->Add("BACK  ->  " + back.ToString("X") + "   (" + e->Message + ")"); }
                }
                cavePreview->Text = String::Join("\r\n", lines);
            }
            catch (Exception^ e) { cavePreview->Text = e->Message; }
        }
        // Looks backwards through the game's code for a big run of zeroes (padding sits near the end)
        void FindSpace(Object^, EventArgs^)
        {
            System::Windows::Forms::Cursor::Current = Cursors::WaitCursor;
            caveFound->Text = "Searching..."; caveFound->Refresh();
            try
            {
                MemoryEntry^ exe = CodeSection(0);
                // Spots already promised to other patches are not free
                List<UInt64>^ taken = gcnew List<UInt64>();
                for each (Patch^ p in Patches())
                {
                    if (p->Cave != 0) { taken->Add(p->Cave); taken->Add(p->Cave + 4096); }
                    if (p->Parts != nullptr)
                        for each (PatchPart^ w in p->Parts) { taken->Add(w->Address); taken->Add(w->Address + w->On->Length); }
                }
                UInt64 pos = exe->end, runEnd = exe->end, bestStart = 0, bestEnd = 0;
                while (pos > exe->start && bestEnd - bestStart < 0x1020)
                {
                    int n = (int)Math::Min((UInt64)65536, pos - exe->start);
                    pos -= n;
                    array<Byte>^ data = Memory()->ReadMemory(pos, n);
                    for (int t = 0; t < taken->Count; t += 2)
                        for (UInt64 a = Math::Max(taken[t], pos); a < Math::Min(taken[t + 1], pos + n); ++a)
                            data[(int)(a - pos)] = 0xFF;
                    for (int i = n - 1; i >= 0; --i)
                    {
                        if (data[i] == 0) continue;
                        if (runEnd - (pos + i + 1) > bestEnd - bestStart) { bestStart = pos + i + 1; bestEnd = runEnd; }
                        runEnd = pos + i;
                    }
                }
                if (pos == exe->start && runEnd - pos > bestEnd - bestStart) { bestStart = pos; bestEnd = runEnd; }
                // Leave a gap, since zeroes right after code can belong to the last instruction
                UInt64 start = (bestStart + 31) & ~(UInt64)15;
                if (bestStart == 0 || start + 32 > bestEnd) { caveFound->Text = "No empty area was found."; return; }
                caveBase = exe->start;
                caveAt->Text = "+" + (start - exe->start).ToString("X");
                caveFound->Text = String::Format("Found {0} empty bytes at {1:X}.", bestEnd - start, start);
            }
            catch (Exception^ e) { caveFound->Text = e->Message; }
        }
        bool AskCave(String^ title, ListViewItem^ item, String^ text, bool chooseKeep, int skip)
        {
            caveItem = item; caveSkip = skip; caveBase = CodeSection(0)->start;
            Form^ f = gcnew Form(); f->Text = title; f->ClientSize = System::Drawing::Size(520, 430);
            f->StartPosition = FormStartPosition::CenterParent; f->FormBorderStyle = System::Windows::Forms::FormBorderStyle::FixedDialog;
            f->MinimizeBox = false; f->MaximizeBox = false;
            Label^ l = gcnew Label(); l->Text = "Your instructions (one per line):"; l->SetBounds(10, 8, 500, 18); f->Controls->Add(l);
            caveBox = gcnew TextBox(); caveBox->Multiline = true; caveBox->AcceptsReturn = true; caveBox->Text = text;
            caveBox->ScrollBars = ScrollBars::Vertical; caveBox->Font = gcnew System::Drawing::Font("Consolas", 10);
            caveBox->SetBounds(10, 28, 500, 110); f->Controls->Add(caveBox);
            caveKeep = gcnew CheckBox(); caveKeep->Text = "Run original instructions after my code"; caveKeep->Checked = true;
            caveKeep->Visible = chooseKeep; caveKeep->SetBounds(10, 144, 500, 22); f->Controls->Add(caveKeep);
            Label^ at = gcnew Label(); at->Text = "Cave offset:"; at->SetBounds(10, 176, 85, 20); f->Controls->Add(at);
            caveAt = gcnew TextBox(); caveAt->SetBounds(100, 173, 230, 23); f->Controls->Add(caveAt);
            Button^ find = gcnew Button(); find->Text = "Find empty space"; find->SetBounds(340, 171, 170, 28);
            find->Click += gcnew EventHandler(this, &DisassemblerForm::FindSpace); f->Controls->Add(find);
            caveFound = gcnew Label(); caveFound->Text = "Empty = allocate new memory (cannot be exported to JSON/SHN).";
            caveFound->SetBounds(10, 204, 500, 20); f->Controls->Add(caveFound);
            Label^ j = gcnew Label(); j->Text = "Jumps that will be written:"; j->SetBounds(10, 232, 500, 18); f->Controls->Add(j);
            cavePreview = gcnew TextBox(); cavePreview->Multiline = true; cavePreview->ReadOnly = true; cavePreview->WordWrap = false;
            cavePreview->ScrollBars = ScrollBars::Both; cavePreview->Font = gcnew System::Drawing::Font("Consolas", 9);
            cavePreview->SetBounds(10, 252, 500, 130); f->Controls->Add(cavePreview);
            Button^ ok = gcnew Button(); ok->Text = "OK"; ok->SetBounds(335, 392, 85, 28);
            ok->DialogResult = System::Windows::Forms::DialogResult::OK; f->Controls->Add(ok);
            Button^ cancel = gcnew Button(); cancel->Text = "Cancel"; cancel->SetBounds(425, 392, 85, 28);
            cancel->DialogResult = System::Windows::Forms::DialogResult::Cancel; f->Controls->Add(cancel);
            f->CancelButton = cancel;
            caveBox->TextChanged += gcnew EventHandler(this, &DisassemblerForm::PreviewCave);
            caveAt->TextChanged += gcnew EventHandler(this, &DisassemblerForm::PreviewCave);
            caveKeep->CheckedChanged += gcnew EventHandler(this, &DisassemblerForm::PreviewCave);
            PreviewCave(nullptr, nullptr);
            Theme::Apply(f);
            return f->ShowDialog(this) == System::Windows::Forms::DialogResult::OK;
        }
        void CaveHere(Object^, EventArgs^)
        {
            try
            {
                ListViewItem^ item = Selected();
                if (!AskCave("Code cave", item, "", true, 0)) return;
                MakeCave(item, "Cave " + item->SubItems[2]->Text, CaveText(), caveKeep->Checked, 0, caveAt->Text->Trim());
            }
            catch (Exception^ e) { Fail(e); }
        }
        static String^ Low32(String^ reg)
        {
            array<String^>^ wide = { "rax", "rbx", "rcx", "rdx", "rsi", "rdi", "rbp" };
            if (Array::IndexOf<String^>(wide, reg) >= 0) return "e" + reg->Substring(1);
            if (reg->StartsWith("r") && !reg->EndsWith("d") && !reg->EndsWith("w") && !reg->EndsWith("b")) return reg + "d";
            return reg;
        }
        // Makes whatever the instruction writes (a register or a memory value) zero instead
        void ZeroHere(Object^, EventArgs^)
        {
            try
            {
                ListViewItem^ item = Selected();
                String^ ins = item->SubItems[2]->Text;
                UInt64 address = safe_cast<UInt64>(item->Tag);
                int space = ins->IndexOf(' ');
                if (space < 0) throw gcnew Exception("This instruction has no value to set.");
                String^ op = ins->Substring(0, space);
                array<String^>^ args = ins->Substring(space + 1)->Split(',');
                for (int i = 0; i < args->Length; ++i) args[i] = args[i]->Trim();
                String^ to = args[0];
                array<String^>^ writers = { "mov", "movzx", "movsx", "movsxd", "add", "sub", "and", "or", "xor", "adc", "sbb",
                    "inc", "dec", "neg", "not", "imul", "shl", "shr", "sar", "lea", "movd", "movq", "movss", "movsd",
                    "movaps", "movups", "addss", "subss", "mulss", "divss", "addsd", "subsd", "mulsd", "divsd",
                    "minss", "maxss", "cvtsi2ss", "cvtsi2sd", "cvtss2sd", "cvtsd2ss", "cvttss2si", "cvttsd2si",
                    "vmovd", "vmovq", "vmovss", "vmovsd", "vmovaps", "vmovups", "vaddss", "vsubss", "vmulss", "vdivss",
                    "vminss", "vmaxss", "vcvtsi2ss", "vcvttss2si" };
                if (Array::IndexOf<String^>(writers, op) < 0 || (op == "imul" && args->Length < 2))
                    throw gcnew Exception("'" + op + "' does not write a value that can be zeroed.");

                List<String^>^ choices = gcnew List<String^>();
                if (to->Contains("["))
                {
                    if (args->Length > 1 && args[1]->Contains("[")) throw gcnew Exception("String copies are not supported.");
                    if (to->Contains("rip")) throw gcnew Exception("This writes a RIP-relative address. Use Code cave.");
                    if (!(to->StartsWith("byte") || to->StartsWith("word") || to->StartsWith("dword") || to->StartsWith("qword")))
                        throw gcnew Exception("Only 1, 2, 4 and 8 byte values can be zeroed.");
                    choices->Add("mov " + to + ", 0");
                }
                else if (to->StartsWith("xmm") || to->StartsWith("ymm"))
                {
                    String^ x = "x" + to->Substring(1);
                    choices->Add(op->StartsWith("v") ? "vxorps " + x + ", " + x + ", " + x : "xorps " + x + ", " + x);
                }
                else
                {
                    if (to == "rsp" || to == "esp" || to == "sp" || to == "spl")
                        throw gcnew Exception("Zeroing the stack pointer would crash the game.");
                    choices->Add("mov " + to + ", 0");                          // leaves flags alone
                    choices->Add("xor " + Low32(to) + ", " + Low32(to));        // shorter
                }

                int room = Bytes(item->SubItems[1]->Text)->Length;
                for each (String^ choice in choices)
                {
                    array<Byte>^ bytes = Keystone::Assemble(choice, address);
                    if (bytes->Length <= room) { Write("Zero " + to, item, bytes); return; }
                }
                // Too long to fit: run it from a code cave in place of the original instruction
                if (!AskCave("Set to zero - needs a code cave", item, choices[0], false, room)) return;
                MakeCave(item, "Zero " + to, CaveText(), true, room, caveAt->Text->Trim());
            }
            catch (Exception^ e) { Fail(e); }
        }
        static bool Near(UInt64 from, UInt64 to)
        {
            Int64 d = (Int64)(to - (from + 5));
            return d >= Int32::MinValue && d <= Int32::MaxValue;
        }
        static array<Byte>^ Jump(UInt64 from, UInt64 to)
        {
            List<Byte>^ j = gcnew List<Byte>();
            if (Near(from, to))
            {
                j->Add(0xE9);   // jmp rel32
                j->AddRange(BitConverter::GetBytes((Int32)(Int64)(to - (from + 5))));
            }
            else
            {
                j->AddRange(gcnew array<Byte>{ 0xFF, 0x25, 0, 0, 0, 0 });   // jmp [rip]
                j->AddRange(BitConverter::GetBytes(to));
            }
            return j->ToArray();
        }
        // Executable section holding the address; address 0 means the game executable
        MemoryEntry^ CodeSection(UInt64 address)
        {
            MemoryEntry^ first = nullptr;
            for each (MemoryEntry^ m in MemoryHelper::GetProcessMaps(pid)->entries)
            {
                if (!(m->prot & 4)) continue;
                if (address == 0)
                {
                    if (m->name == "executable") return m;
                    if (first == nullptr) first = m;
                }
                else if (address >= m->start && address < m->end) return m;
            }
            if (first != nullptr) return first;
            throw gcnew Exception("That address is not in executable memory.");
        }
        array<Byte>^ CaveBody(Patch^ p, UInt64 cave)
        {
            List<Byte>^ body = gcnew List<Byte>();
            if (p->Asm != "") body->AddRange(Keystone::Assemble(p->Asm, cave));
            if (p->Keep) for (int i = p->Skip; i < p->Original->Length; ++i) body->Add(p->Original[i]);
            body->AddRange(Jump(cave + body->Count, p->Address + p->Original->Length));   // back
            if (body->Count > 4096) throw gcnew Exception("Code cave is too large.");
            return body->ToArray();
        }
        static array<Byte>^ Hook(Patch^ p, UInt64 cave)
        {
            List<Byte>^ hook = gcnew List<Byte>(Jump(p->Address, cave));
            if (hook->Count > p->Original->Length)
                throw gcnew Exception("The new memory is too far for this patch. Create the cave again.");
            while (hook->Count < p->Original->Length) hook->Add(0x90);
            return hook->ToArray();
        }
        // Checks a chosen cave spot and returns what is there now
        array<Byte>^ EmptySpot(Patch^ p, UInt64 cave, int count)
        {
            if (cave < p->Address + p->Original->Length && p->Address < cave + count)
                throw gcnew Exception("The cave overlaps the hooked instructions.");
            if (cave + count > CodeSection(cave)->end) throw gcnew Exception("The cave runs past its section.");
            CheckNoBreakpoint(cave, count);
            array<Byte>^ old = Memory()->ReadMemory(cave, count);
            for each (Byte v in old)
                if (v != 0 && v != 0xCC) throw gcnew Exception(String::Format("That spot is not empty (needs {0} bytes of 00 or CC).", count));
            return old;
        }
        void BuildCave(Patch^ p)
        {
            UInt64 cave = p->Cave != 0 ? p->Cave : MemoryHelper::Allocate(pid, 4096);
            if (cave == 0) throw gcnew Exception("Could not allocate memory.");
            array<Byte>^ body = CaveBody(p, cave);
            array<Byte>^ hook = Hook(p, cave);
            p->CaveOld = nullptr;
            if (p->Cave != 0) p->CaveOld = EmptySpot(p, cave, body->Length);
            Memory()->WriteMemory(cave, body);
            p->Patched = hook;
            p->BuiltAt = cave;
            p->BackAt = cave + body->Length - (Near(cave + body->Length, p->Address + p->Original->Length) ? 5 : 14);
            status->Text = String::Format("Cave written. {0:X}: jmp {1:X}  |  {2:X}: jmp {3:X}",
                p->Address, cave, p->BackAt, p->Address + p->Original->Length);
        }
        static bool Same(array<Byte>^ a, array<Byte>^ b) { return BitConverter::ToString(a) == BitConverter::ToString(b); }
        // All writes of an imported cheat go in together, after every one has been checked
        void ToggleParts(Patch^ p, bool on)
        {
            for each (PatchPart^ part in p->Parts)
            {
                array<Byte>^ expected = on ? part->Off : part->On;
                if (on) CheckNoBreakpoint(part->Address, part->On->Length);
                if (!Same(Memory()->ReadMemory(part->Address, expected->Length), expected))
                    throw gcnew Exception("Bytes at " + part->Address.ToString("X") + " do not match; cheat not written.");
            }
            // Enable in file order (cave, then hook); disable in reverse (hook, then cave)
            for (int i = 0; i < p->Parts->Count; ++i)
            {
                PatchPart^ part = p->Parts[on ? i : p->Parts->Count - 1 - i];
                Memory()->WriteMemory(part->Address, on ? part->On : part->Off);
            }
            status->Text = on ? "Patch applied." : "Original restored.";
        }
        // Applies or restores a patch, only if the expected bytes are there
        bool SetPatch(Patch^ p, bool on)
        {
            try
            {
                if (p->Parts != nullptr) ToggleParts(p, on);
                else
                {
                    array<Byte>^ expected = on ? p->Original : p->Patched;
                    if (!Same(Memory()->ReadMemory(p->Address, expected->Length), expected))
                        throw gcnew Exception("Bytes at this address do not match; patch not written.");
                    if (on && p->Asm != nullptr) BuildCave(p);
                    Memory()->WriteMemory(p->Address, on ? p->Patched : p->Original);
                    // Hook is gone, so empty the chosen spot again
                    if (!on && p->CaveOld != nullptr) Memory()->WriteMemory(p->Cave, p->CaveOld);
                    status->Text = !on ? "Original restored." : p->Asm != nullptr ? status->Text : "Patch applied.";
                }
                p->Applied = on;
                return true;
            }
            catch (Exception^ ex) { Fail(ex); return false; }
        }
        void RemovePatch(Object^, EventArgs^)
        {
            if (patches->CurrentRow == nullptr) { status->Text = "Select a trainer entry first."; return; }
            DataGridViewRow^ row = patches->CurrentRow;
            Patch^ p = PatchOf(row);
            if (p->Applied && !SetPatch(p, false) && MessageBox::Show(this,
                "The original bytes could not be restored. Remove the entry anyway?", "Remove",
                MessageBoxButtons::YesNo) != System::Windows::Forms::DialogResult::Yes) return;
            patches->Rows->Remove(row);
            try { Reload(); } catch (Exception^ e) { Fail(e); }
        }

        // ---- JSON and SHN export ----
        static PatchPart^ Part(UInt64 address, array<Byte>^ off, array<Byte>^ on)
        {
            PatchPart^ part = gcnew PatchPart();
            part->Address = address; part->Off = off; part->On = on;
            return part;
        }
        // The writes a patch makes, with every address checked against the executable
        List<PatchPart^>^ Writes(Patch^ p, MemoryEntry^ exe)
        {
            if (p->Parts != nullptr) return p->Parts;
            List<PatchPart^>^ list = gcnew List<PatchPart^>();
            if (p->Asm != nullptr)
            {
                if (p->Cave == 0)
                    throw gcnew Exception("'" + p->Name + "' uses allocated memory, which a trainer file cannot describe. Recreate it with a cave offset.");
                if (p->Cave < exe->start || p->Cave >= exe->end)
                    throw gcnew Exception("'" + p->Name + "': the cave is outside the game executable.");
                array<Byte>^ body = CaveBody(p, p->Cave);
                array<Byte>^ old = p->CaveOld != nullptr && p->CaveOld->Length == body->Length
                    ? p->CaveOld : EmptySpot(p, p->Cave, body->Length);
                list->Add(Part(p->Cave, old, body));
                list->Add(Part(p->Address, p->Original, Hook(p, p->Cave)));
            }
            else list->Add(Part(p->Address, p->Original, p->Patched));
            for each (PatchPart^ part in list)
                if (part->Address < exe->start || part->Address >= exe->end)
                    throw gcnew Exception("'" + p->Name + "' is outside the game executable and has no fixed offset.");
            return list;
        }
        // param.sfo: a table of named values
        static Dictionary<String^, String^>^ ParseSfo(array<Byte>^ d)
        {
            if (d->Length < 20 || d[1] != 'P' || d[2] != 'S' || d[3] != 'F') throw gcnew Exception("Not a param.sfo file.");
            int keys = BitConverter::ToInt32(d, 8), data = BitConverter::ToInt32(d, 12), count = BitConverter::ToInt32(d, 16);
            Dictionary<String^, String^>^ values = gcnew Dictionary<String^, String^>();
            array<wchar_t>^ nul = { L'\0' };
            for (int i = 0; i < count; ++i)
            {
                int entry = 20 + i * 16;
                int key = keys + BitConverter::ToUInt16(d, entry);
                int format = BitConverter::ToUInt16(d, entry + 2);
                if (format != 0x0204 && format != 0x0004) continue;   // text only
                int end = Array::IndexOf<Byte>(d, 0, key);
                String^ name = System::Text::Encoding::UTF8->GetString(d, key, end - key);
                values[name] = System::Text::Encoding::UTF8->GetString(d, data + BitConverter::ToInt32(d, entry + 12),
                    BitConverter::ToInt32(d, entry + 4))->Trim(nul);
            }
            return values;
        }
        // Needs GoldHEN's FTP server (port 2121). appmeta reflects the installed update.
        static Dictionary<String^, String^>^ ReadSfo(String^ id)
        {
            System::Net::FtpWebRequest^ request = safe_cast<System::Net::FtpWebRequest^>(System::Net::WebRequest::Create(
                "ftp://" + Util::ConsoleIP + ":2121/system_data/priv/appmeta/" + id + "/param.sfo"));
            request->Method = System::Net::WebRequestMethods::Ftp::DownloadFile;
            request->Proxy = nullptr; request->KeepAlive = false;
            request->Timeout = 4000; request->ReadWriteTimeout = 4000;
            System::Net::WebResponse^ response = request->GetResponse();
            try
            {
                MemoryStream^ copy = gcnew MemoryStream();
                response->GetResponseStream()->CopyTo(copy);
                return ParseSfo(copy->ToArray());
            }
            finally { response->Close(); }
        }
        // The running game overrides whatever a loaded file said. Returns a note for the dialog.
        String^ DefaultHeader()
        {
            Nullable<ProcessInfo> found = MemoryHelper::GetProcessInfo(pid);
            if (found.HasValue)
            {
                ProcessInfo info = found.Value;
                if (!String::IsNullOrEmpty(info.titleid))
                {
                    if (titleId != info.titleid) { gameName = ""; gameVersion = ""; }
                    titleId = info.titleid;
                }
                if (!String::IsNullOrEmpty(info.name)) processName = info.name;
            }
            if (String::IsNullOrEmpty(processName)) processName = "eboot.bin";
            try
            {
                Dictionary<String^, String^>^ sfo = ReadSfo(titleId);
                gameName = sfo["TITLE"];
                gameVersion = sfo["APP_VER"];
                return "Name and version read from the console.";
            }
            catch (Exception^ e)
            {
                if (String::IsNullOrEmpty(gameVersion)) gameVersion = (gcnew GameInfo())->Version;
                return "Could not read param.sfo (" + e->Message + ") Turn on GoldHEN's FTP server, or type the values.";
            }
        }
        bool AskHeader()
        {
            String^ note = DefaultHeader();
            Form^ f = gcnew Form(); f->Text = "Trainer details"; f->ClientSize = System::Drawing::Size(360, 250);
            f->StartPosition = FormStartPosition::CenterParent;
            array<String^>^ names = { "Game name", "Title ID", "Version (e.g. 01.00)", "Author", "Process" };
            array<String^>^ values = { gameName, titleId, gameVersion, author, processName };
            array<TextBox^>^ boxes = gcnew array<TextBox^>(names->Length);
            for (int i = 0; i < names->Length; ++i)
            {
                Label^ l = gcnew Label(); l->Text = names[i]; l->SetBounds(10, 14 + i * 30, 120, 20); f->Controls->Add(l);
                boxes[i] = gcnew TextBox(); boxes[i]->Text = values[i]; boxes[i]->SetBounds(135, 10 + i * 30, 215, 23);
                f->Controls->Add(boxes[i]);
            }
            Label^ from = gcnew Label(); from->Text = note; from->SetBounds(10, 162, 340, 48); f->Controls->Add(from);
            Button^ ok = gcnew Button(); ok->Text = "OK"; ok->SetBounds(270, 215, 80, 27);
            ok->DialogResult = System::Windows::Forms::DialogResult::OK; f->Controls->Add(ok); f->AcceptButton = ok;
            Theme::Apply(f);
            if (f->ShowDialog(this) != System::Windows::Forms::DialogResult::OK) return false;
            gameName = boxes[0]->Text->Trim(); titleId = boxes[1]->Text->Trim(); gameVersion = boxes[2]->Text->Trim();
            author = boxes[3]->Text->Trim(); processName = boxes[4]->Text->Trim();
            if (titleId == "" || gameVersion == "") throw gcnew Exception("Title ID and version are required.");
            return true;
        }
        void ExportJson(Object^, EventArgs^) { Export(false); }
        void ExportShn(Object^, EventArgs^) { Export(true); }
        void Export(bool shn)
        {
            try
            {
                patches->EndEdit();   // keep a name that is still being typed
                if (patches->Rows->Count == 0) throw gcnew Exception("There are no patches to export.");
                if (!AskHeader()) return;
                // Build everything first so a bad patch never leaves half a file
                MemoryEntry^ exe = CodeSection(0);
                List<String^>^ names = gcnew List<String^>();
                List<List<PatchPart^>^>^ mods = gcnew List<List<PatchPart^>^>();
                List<PatchPart^>^ caves = gcnew List<PatchPart^>();
                for each (Patch^ p in Patches())
                {
                    List<PatchPart^>^ writes = Writes(p, exe);
                    if (p->Asm != nullptr)
                    {
                        PatchPart^ cave = writes[0];
                        for each (PatchPart^ other in caves)
                            if (cave->Address < other->Address + other->On->Length && other->Address < cave->Address + cave->On->Length)
                                throw gcnew Exception("Two code caves overlap. Give each its own offset.");
                        caves->Add(cave);
                    }
                    for each (PatchPart^ w in writes)
                        if (!w->Absolute && w->Address < exe->start)
                            throw gcnew Exception("'" + p->Name + "' is below the game's base address.");
                    names->Add(p->Name); mods->Add(writes);
                }
                String^ extension = shn ? gcnew String(".shn") : gcnew String(".json");
                SaveFileDialog^ dlg = gcnew SaveFileDialog();
                dlg->Filter = shn ? gcnew String("SHN trainer|*.shn") : gcnew String("GoldHEN JSON|*.json");
                String^ suffix = processName == "eboot.bin" ? gcnew String("") : "_" + processName;
                dlg->FileName = titleId + "_" + gameVersion + suffix + extension;
                if (dlg->ShowDialog(this) != System::Windows::Forms::DialogResult::OK) return;
                if (shn) WriteShn(dlg->FileName, names, mods, exe->start);
                else WriteJson(dlg->FileName, names, mods, exe->start);
                status->Text = String::Format("Exported {0} cheat(s).", mods->Count);
            }
            catch (Exception^ e) { Fail(e); }
        }
        static String^ Offset(PatchPart^ w, UInt64 base_)
        {
            UInt64 value = w->Absolute ? w->Address : w->Address - base_;
            return value.ToString("X");
        }
        static String^ Quote(String^ s)
        {
            System::Text::StringBuilder^ b = gcnew System::Text::StringBuilder("\"");
            for each (wchar_t c in (s == nullptr ? gcnew String("") : s))
            {
                if (c == L'"' || c == L'\\') b->Append(L'\\')->Append(c);
                else if (c < 32) b->Append(L' ');
                else b->Append(c);
            }
            return b->Append(L'"')->ToString();
        }
        void WriteJson(String^ path, List<String^>^ names, List<List<PatchPart^>^>^ mods, UInt64 base_)
        {
            List<String^>^ entries = gcnew List<String^>();
            for (int i = 0; i < mods->Count; ++i)
            {
                List<String^>^ memory = gcnew List<String^>();
                for each (PatchPart^ w in mods[i])
                    memory->Add("        { \"offset\": " + Quote(Offset(w, base_))
                        + ", \"on\": " + Quote(BitConverter::ToString(w->On)->Replace("-", ""))
                        + ", \"off\": " + Quote(BitConverter::ToString(w->Off)->Replace("-", ""))
                        + (w->Absolute ? gcnew String(", \"absolute\": true }") : gcnew String(" }")));
                entries->Add("    {\n      \"name\": " + Quote(names[i]) + ",\n      \"type\": \"checkbox\",\n      \"memory\": [\n"
                    + String::Join(",\n", memory) + "\n      ]\n    }");
            }
            String^ json = "{\n  \"name\": " + Quote(gameName) + ",\n  \"id\": " + Quote(titleId)
                + ",\n  \"version\": " + Quote(gameVersion) + ",\n  \"process\": " + Quote(processName)
                + ",\n  \"mods\": [\n" + String::Join(",\n", entries)
                + "\n  ],\n  \"credits\": [ " + Quote(author) + " ]\n}\n";
            File::WriteAllText(path, json, gcnew System::Text::UTF8Encoding(false));
        }
        void WriteShn(String^ path, List<String^>^ names, List<List<PatchPart^>^>^ mods, UInt64 base_)
        {
            System::Xml::XmlWriterSettings^ settings = gcnew System::Xml::XmlWriterSettings();
            settings->Indent = true; settings->Encoding = gcnew System::Text::UTF8Encoding(false);
            System::Xml::XmlWriter^ x = System::Xml::XmlWriter::Create(path, settings);
            try
            {
                x->WriteStartElement("Trainer");
                x->WriteAttributeString("Game", gameName);
                x->WriteAttributeString("Moder", author);
                x->WriteAttributeString("Cusa", titleId);
                x->WriteAttributeString("Version", gameVersion);
                x->WriteAttributeString("Process", processName);
                for (int i = 0; i < mods->Count; ++i)
                {
                    x->WriteStartElement("Cheat");
                    x->WriteAttributeString("Text", names[i]);
                    x->WriteAttributeString("Description", "");
                    for each (PatchPart^ w in mods[i])
                    {
                        x->WriteStartElement("Cheatline");
                        if (w->Absolute) x->WriteElementString("Absolute", "True");
                        x->WriteElementString("Offset", Offset(w, base_));
                        x->WriteElementString("Section", "0");
                        x->WriteElementString("ValueOn", BitConverter::ToString(w->On));
                        x->WriteElementString("ValueOff", BitConverter::ToString(w->Off));
                        x->WriteEndElement();
                    }
                    x->WriteEndElement();
                }
                x->WriteEndElement();
            }
            finally { delete x; }
        }

        // ---- JSON and SHN import ----
        static String^ Field(Dictionary<String^, Object^>^ d, String^ key)
        {
            Object^ v;
            return d->TryGetValue(key, v) && v != nullptr ? v->ToString() : gcnew String("");
        }
        static PatchPart^ ReadPart(String^ offset, String^ on, String^ off, bool absolute, UInt64 base_)
        {
            PatchPart^ part = Part((absolute ? 0 : base_) + Hex(offset), Bytes(off), Bytes(on));
            part->Absolute = absolute;
            if (part->On->Length == 0 || part->On->Length != part->Off->Length)
                throw gcnew Exception("'on' and 'off' must be the same, non-zero length.");
            return part;
        }
        void AddImported(String^ name, List<PatchPart^>^ parts)
        {
            Patch^ p = gcnew Patch();
            p->Name = name->Replace("\t", " ")->Replace("\r", " ")->Replace("\n", " ");
            p->Parts = parts; p->Address = parts[parts->Count - 1]->Address;
            AddRow(p);
        }
        // Returns how many cheats could not be read
        int LoadJson(String^ path, UInt64 base_)
        {
            System::Web::Script::Serialization::JavaScriptSerializer^ reader =
                gcnew System::Web::Script::Serialization::JavaScriptSerializer();
            Dictionary<String^, Object^>^ root =
                safe_cast<Dictionary<String^, Object^>^>(reader->DeserializeObject(File::ReadAllText(path)));
            gameName = Field(root, "name"); titleId = Field(root, "id");
            gameVersion = Field(root, "version"); processName = Field(root, "process");
            if (root->ContainsKey("credits"))
            {
                List<String^>^ who = gcnew List<String^>();
                for each (Object^ c in safe_cast<System::Collections::IEnumerable^>(root["credits"])) who->Add(c->ToString());
                author = String::Join(", ", who);
            }
            int skipped = 0;
            for each (Object^ m in safe_cast<System::Collections::IEnumerable^>(root["mods"]))
            {
                try
                {
                    Dictionary<String^, Object^>^ mod = safe_cast<Dictionary<String^, Object^>^>(m);
                    List<PatchPart^>^ parts = gcnew List<PatchPart^>();
                    for each (Object^ o in safe_cast<System::Collections::IEnumerable^>(mod["memory"]))
                    {
                        Dictionary<String^, Object^>^ line = safe_cast<Dictionary<String^, Object^>^>(o);
                        String^ section = Field(line, "section");
                        if (section != "" && section != "0") throw gcnew Exception("Unsupported section.");
                        parts->Add(ReadPart(Field(line, "offset"), Field(line, "on"), Field(line, "off"),
                            Field(line, "absolute")->ToLower() == "true", base_));
                    }
                    if (parts->Count == 0) throw gcnew Exception("Empty cheat.");
                    AddImported(Field(mod, "name"), parts);
                }
                catch (Exception^) { ++skipped; }
            }
            return skipped;
        }
        static String^ Child(System::Xml::XmlNode^ node, String^ name)
        {
            System::Xml::XmlNode^ c = node->SelectSingleNode(name);
            return c == nullptr ? gcnew String("") : c->InnerText->Trim();
        }
        int LoadShn(String^ path, UInt64 base_)
        {
            System::Xml::XmlDocument^ doc = gcnew System::Xml::XmlDocument();
            doc->LoadXml(File::ReadAllText(path));   // ignores a wrong encoding declaration
            System::Xml::XmlElement^ root = doc->DocumentElement;
            gameName = root->GetAttribute("Game"); author = root->GetAttribute("Moder");
            titleId = root->GetAttribute("Cusa"); gameVersion = root->GetAttribute("Version");
            processName = root->GetAttribute("Process");
            // Startup blocks are not supported; count them so the person is told
            int skipped = root->SelectNodes("StartUP")->Count;
            for each (System::Xml::XmlNode^ cheat in root->SelectNodes("Cheat"))
            {
                try
                {
                    List<PatchPart^>^ parts = gcnew List<PatchPart^>();
                    for each (System::Xml::XmlNode^ line in cheat->SelectNodes("Cheatline"))
                    {
                        String^ section = Child(line, "Section");
                        if (section != "" && section != "0") throw gcnew Exception("Unsupported section.");
                        parts->Add(ReadPart(Child(line, "Offset"), Child(line, "ValueOn"), Child(line, "ValueOff"),
                            Child(line, "Absolute")->ToLower() == "true", base_));
                    }
                    if (parts->Count == 0) throw gcnew Exception("Empty cheat.");
                    AddImported(safe_cast<System::Xml::XmlElement^>(cheat)->GetAttribute("Text"), parts);
                }
                catch (Exception^) { ++skipped; }
            }
            return skipped;
        }

        void Save(Object^, EventArgs^)
        {
            SaveFileDialog^ dlg = gcnew SaveFileDialog(); dlg->Filter = "Trainer project|*.trainer";
            patches->EndEdit();
            if (dlg->ShowDialog(this) != System::Windows::Forms::DialogResult::OK) return;
            List<String^>^ lines = gcnew List<String^>();
            for each (Patch^ p in Patches())
            {
                if (p->Parts != nullptr)
                {
                    List<String^>^ parts = gcnew List<String^>();
                    for each (PatchPart^ w in p->Parts)
                        parts->Add(String::Join(",", w->Address.ToString("X"), BitConverter::ToString(w->Off),
                            BitConverter::ToString(w->On), w->Absolute.ToString()));
                    lines->Add(String::Join("\t", p->Name, "*", String::Join(";", parts)));
                }
                else lines->Add(String::Join("\t", p->Name, p->Address.ToString("X"),
                    BitConverter::ToString(p->Original), p->Asm != nullptr ? "" : BitConverter::ToString(p->Patched),
                    p->Asm, p->Keep.ToString(), p->Cave.ToString("X"), p->Skip.ToString()));
            }
            try { File::WriteAllLines(dlg->FileName, lines); } catch (Exception^ e) { Fail(e); }
        }
        void Load_(Object^, EventArgs^)
        {
            OpenFileDialog^ dlg = gcnew OpenFileDialog(); dlg->Filter = "Trainers|*.trainer;*.json;*.shn";
            if (dlg->ShowDialog(this) != System::Windows::Forms::DialogResult::OK) return;
            try
            {
                String^ type = Path::GetExtension(dlg->FileName)->ToLower();
                if (type == ".json" || type == ".shn")
                {
                    UInt64 base_ = CodeSection(0)->start;
                    int before = patches->Rows->Count;
                    int skipped = type == ".json" ? LoadJson(dlg->FileName, base_) : LoadShn(dlg->FileName, base_);
                    status->Text = String::Format("Loaded {0} cheat(s)", patches->Rows->Count - before);
                    if (skipped > 0) status->Text += String::Format(", skipped {0} unsupported", skipped);
                    Nullable<ProcessInfo> found = MemoryHelper::GetProcessInfo(pid);
                    if (found.HasValue && found.Value.titleid != titleId)
                        status->Text += ". Warning: file is for " + titleId + ", game is " + found.Value.titleid;
                    return;
                }
                for each (String^ line in File::ReadAllLines(dlg->FileName))
                {
                    array<String^>^ f = line->Split('\t');
                    Patch^ p = gcnew Patch();
                    if (f->Length > 2 && f[1] == "*")
                    {
                        List<PatchPart^>^ parts = gcnew List<PatchPart^>();
                        for each (String^ text in f[2]->Split(';'))
                        {
                            array<String^>^ w = text->Split(',');
                            PatchPart^ part = Part(Hex(w[0]), Bytes(w[1]), Bytes(w[2]));
                            part->Absolute = Boolean::Parse(w[3]);
                            parts->Add(part);
                        }
                        AddImported(f[0], parts);
                        continue;
                    }
                    p->Name = f[0]; p->Address = Hex(f[1]); p->Original = Bytes(f[2]); p->Patched = Bytes(f[3]);
                    if (f->Length > 5 && f[3] == "") { p->Asm = f[4]; p->Keep = Boolean::Parse(f[5]); }
                    if (f->Length > 6) p->Cave = Hex(f[6]);
                    if (f->Length > 7) p->Skip = Int32::Parse(f[7]);
                    AddRow(p);
                }
            }
            catch (Exception^ e) { Fail(e); }
        }
    };
}
