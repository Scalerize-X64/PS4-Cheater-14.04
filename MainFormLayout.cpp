#include "MainForm.h"
#include "Theme.h"

using namespace System;
using namespace System::ComponentModel;
using namespace System::Windows::Forms;
using System::Drawing::Color;

namespace PS4_Cheater
{
    static Color Dark() { return Color::FromArgb(37, 37, 38); }

    static void Add(Control^ parent, Control^ c, int x, int y, int w, int h, AnchorStyles anchor)
    {
        c->Location = System::Drawing::Point(x, y);
        c->Size = System::Drawing::Size(w, h);
        c->Anchor = anchor;
        parent->Controls->Add(c);
    }

    static Button^ MakeButton(String^ text, EventHandler^ click)
    {
        Button^ b = gcnew Button();
        b->Text = text;
        b->BackColor = Dark();
        b->ForeColor = Color::White;
        b->FlatStyle = FlatStyle::Flat;
        b->FlatAppearance->BorderColor = Color::FromArgb(100, 100, 100);
        b->FlatAppearance->MouseDownBackColor = Color::FromArgb(0, 122, 204);
        b->FlatAppearance->MouseOverBackColor = Color::FromArgb(84, 84, 92);
        b->UseMnemonic = false;
        b->Click += click;
        return b;
    }

    static ComboBox^ MakeCombo()
    {
        ComboBox^ c = gcnew ComboBox();
        c->DropDownStyle = ComboBoxStyle::DropDownList;
        c->FlatStyle = FlatStyle::Flat;
        c->BackColor = Dark();
        c->ForeColor = Color::White;
        return c;
    }

    static TextBox^ MakeText(String^ text, int maxLength)
    {
        TextBox^ t = gcnew TextBox();
        t->Text = text;
        t->MaxLength = maxLength;
        t->BackColor = Dark();
        t->ForeColor = Color::White;
        t->BorderStyle = BorderStyle::FixedSingle;
        return t;
    }

    static Label^ MakeLabel(String^ text, Color color)
    {
        Label^ l = gcnew Label();
        l->Text = text;
        l->AutoSize = true;
        l->ForeColor = color;
        return l;
    }

    static CheckBox^ MakeCheck(String^ text)
    {
        CheckBox^ c = gcnew CheckBox();
        c->Text = text;
        c->AutoSize = true;
        return c;
    }

    static void Item(ContextMenuStrip^ menu, String^ text, EventHandler^ click)
    {
        menu->Items->Add(gcnew ToolStripMenuItem(text, nullptr, click));
    }

    static SplitContainer^ MakeSplit(Control^ parent, Orientation orientation, int w, int h, int distance)
    {
        SplitContainer^ s = gcnew SplitContainer();
        s->Orientation = orientation;
        s->Size = System::Drawing::Size(w, h);
        s->SplitterDistance = distance;
        s->Dock = DockStyle::Fill;
        parent->Controls->Add(s);
        return s;
    }

    static void Column(DataGridView^ grid, DataGridViewColumn^ column, String^ header, int width, bool readOnly)
    {
        column->HeaderText = header;
        column->Width = width;
        column->ReadOnly = readOnly;
        if (column->GetType() == DataGridViewTextBoxColumn::typeid)
            column->SortMode = DataGridViewColumnSortMode::NotSortable;
        grid->Columns->Add(column);
    }

    static BackgroundWorker^ MakeWorker(DoWorkEventHandler^ work, ProgressChangedEventHandler^ progress,
        RunWorkerCompletedEventHandler^ completed)
    {
        BackgroundWorker^ w = gcnew BackgroundWorker();
        w->WorkerReportsProgress = true;
        w->WorkerSupportsCancellation = true;
        w->DoWork += work;
        w->ProgressChanged += progress;
        w->RunWorkerCompleted += completed;
        return w;
    }

#define ON(name) gcnew EventHandler(this, &MainForm::name)

    void MainForm::InitializeComponent()
    {
        AnchorStyles T = AnchorStyles::Top, B = AnchorStyles::Bottom,
            L = AnchorStyles::Left, R = AnchorStyles::Right;

        components = gcnew System::ComponentModel::Container();
        SuspendLayout();
        AutoScaleDimensions = System::Drawing::SizeF(6.0f, 12.0f);
        AutoScaleMode = System::Windows::Forms::AutoScaleMode::Font;
        ClientSize = System::Drawing::Size(1011, 647);
        BackColor = Color::FromArgb(45, 45, 45);
        ForeColor = Color::Silver;

        SplitContainer^ main = MakeSplit(this, Orientation::Vertical, 1011, 647, 703);
        SplitContainer^ left = MakeSplit(main->Panel1, Orientation::Horizontal, 703, 647, 323);
        SplitContainer^ right = MakeSplit(main->Panel2, Orientation::Horizontal, 304, 647, 166);
        right->FixedPanel = FixedPanel::Panel1;
        Control^ top = right->Panel1;
        Control^ scan = right->Panel2;
        Control^ cheats = left->Panel2;

        // Scan results
        result_list_view = gcnew ListView();
        result_list_view->View = View::Details;
        result_list_view->FullRowSelect = true;
        result_list_view->GridLines = true;
        result_list_view->HeaderStyle = ColumnHeaderStyle::Nonclickable;
        result_list_view->Dock = DockStyle::Fill;
        result_list_view->Columns->Add("Address", 105);
        result_list_view->Columns->Add("Type", 75);
        result_list_view->Columns->Add("Value", 105);
        result_list_view->Columns->Add("Previous", 105);
        result_list_view->Columns->Add("Hex", 95);
        result_list_view->Columns->Add("Section", 180);
        result_list_view->Resize += ON(result_list_view_Resize);
        result_list_view->DoubleClick += ON(result_list_view_DoubleClick);
        result_list_view->VirtualMode = true;
        result_list_view->RetrieveVirtualItem +=
            gcnew RetrieveVirtualItemEventHandler(this, &MainForm::result_list_view_RetrieveItem);
        ListView::typeid->GetProperty("DoubleBuffered", System::Reflection::BindingFlags::Instance
            | System::Reflection::BindingFlags::NonPublic)->SetValue(result_list_view, true, nullptr);
        System::Windows::Forms::ContextMenuStrip^ resultMenu = gcnew System::Windows::Forms::ContextMenuStrip(components);
        Item(resultMenu, "Add to Cheat List", ON(result_list_view_add_to_cheat_list_Click));
        resultMenu->Items->Add(gcnew ToolStripSeparator());
        Item(resultMenu, "Hex Editor", ON(result_list_view_hex_item_Click));
        result_hex_item = resultMenu->Items[resultMenu->Items->Count - 1];
        Item(resultMenu, "Open in disassembler", ON(result_list_view_disassemble_Click));
        result_asm_item = resultMenu->Items[resultMenu->Items->Count - 1];
        resultMenu->Opening += gcnew CancelEventHandler(this, &MainForm::result_menu_Opening);
        result_list_view->ContextMenuStrip = resultMenu;
        left->Panel1->Controls->Add(result_list_view);
        result_list_view_Resize(result_list_view, EventArgs::Empty);

        // Cheat list toolbar stays separate from the grid so its scrollbars always fit.
        Panel^ cheatToolbar = gcnew Panel();
        cheatToolbar->Dock = DockStyle::Top;
        cheatToolbar->Height = 36;
        cheatToolbar->Padding = System::Windows::Forms::Padding(2);
        Button^ newCheatButton = MakeButton("Add New Cheat", ON(add_address_btn_Click));
        Button^ refreshCheatButton = MakeButton("Refresh Values", ON(refresh_cheat_list_Click));
        Button^ saveCheatButton = MakeButton("Save Cheats", ON(save_address_btn_Click));
        Button^ loadCheatButton = MakeButton("Load Cheats", ON(load_address_btn_Click));
        array<Button^>^ toolbarButtons = gcnew array<Button^>(4);
        toolbarButtons[0] = newCheatButton;
        toolbarButtons[1] = refreshCheatButton;
        toolbarButtons[2] = saveCheatButton;
        toolbarButtons[3] = loadCheatButton;
        for (int i = 0; i < toolbarButtons->Length; ++i)
        {
            toolbarButtons[i]->Location = System::Drawing::Point(2 + i * 210, 2);
            toolbarButtons[i]->Size = System::Drawing::Size(206, 27);
            toolbarButtons[i]->Anchor = AnchorStyles::Top | AnchorStyles::Left;
            cheatToolbar->Controls->Add(toolbarButtons[i]);
        }

        cheat_list_view = gcnew DataGridView();
        cheat_list_view->AllowUserToAddRows = false;
        cheat_list_view->AllowUserToResizeRows = false;
        cheat_list_view->RowHeadersVisible = false;
        cheat_list_view->SelectionMode = DataGridViewSelectionMode::CellSelect;
        cheat_list_view->MultiSelect = true;

        // Order must match the CHEAT_LIST_ constants
        Column(cheat_list_view, gcnew DataGridViewTextBoxColumn(), "Address", 100, true);
        Column(cheat_list_view, gcnew DataGridViewTextBoxColumn(), "Type", 92, true);
        Column(cheat_list_view, gcnew DataGridViewTextBoxColumn(), "Value", 100, true);
        Column(cheat_list_view, gcnew DataGridViewTextBoxColumn(), "Section", 250, true);
        Column(cheat_list_view, gcnew DataGridViewCheckBoxColumn(), "Lock", 35, false);
        DataGridViewTextBoxColumn^ description = gcnew DataGridViewTextBoxColumn();
        Column(cheat_list_view, description, "Description", 100, true);
        description->AutoSizeMode = DataGridViewAutoSizeColumnMode::Fill;

        cheat_list_view->CellContentClick += gcnew DataGridViewCellEventHandler(this, &MainForm::cheat_list_view_CellClick);
        cheat_list_view->CellMouseDoubleClick +=
            gcnew DataGridViewCellMouseEventHandler(this, &MainForm::cheat_list_view_CellMouseDoubleClick);
        cheat_list_view->MouseDown += gcnew MouseEventHandler(this, &MainForm::cheat_list_view_MouseDown);
        cheat_list_view->CellEndEdit += gcnew DataGridViewCellEventHandler(this, &MainForm::cheat_list_view_CellEndEdit);
        cheat_list_view->RowsRemoved += gcnew DataGridViewRowsRemovedEventHandler(this, &MainForm::cheat_list_view_RowsRemoved);

        System::Windows::Forms::ContextMenuStrip^ cheatMenu = gcnew System::Windows::Forms::ContextMenuStrip(components);
        Item(cheatMenu, "Hex Editor", ON(cheat_list_item_hex_view_Click));
        cheat_hex_item = cheatMenu->Items[cheatMenu->Items->Count - 1];
        Item(cheatMenu, "Open in disassembler", ON(cheat_list_item_disassemble_Click));
        cheat_asm_item = cheatMenu->Items[cheatMenu->Items->Count - 1];
        Item(cheatMenu, "Edit", ON(cheat_list_item_edit_Click));
        cheat_edit_item = cheatMenu->Items[cheatMenu->Items->Count - 1];
        cheatMenu->Opening += gcnew CancelEventHandler(this, &MainForm::cheat_menu_Opening);
        cheatMenu->Items->Add(gcnew ToolStripSeparator());
        Item(cheatMenu, "Lock", ON(cheat_list_item_lock_Click));
        Item(cheatMenu, "Unlock", ON(cheat_list_time_unlock_Click));
        cheatMenu->Items->Add(gcnew ToolStripSeparator());
        Item(cheatMenu, "Find Pointer", ON(cheat_list_item_find_pointer_Click));
        cheat_find_item = cheatMenu->Items[cheatMenu->Items->Count - 1];
        cheatMenu->Items->Add(gcnew ToolStripSeparator());
        Item(cheatMenu, "Delete", ON(cheat_list_item_delete_Click));
        cheat_list_view->ContextMenuStrip = cheatMenu;
        cheat_list_view->Dock = DockStyle::Fill;
        cheat_list_view->Margin = System::Windows::Forms::Padding(0);
        cheat_list_view->ScrollBars = ScrollBars::Both;
        cheats->Controls->Add(cheat_list_view);
        cheats->Controls->Add(cheatToolbar);

        // Connection panel
        ip_box = MakeText("", 15);
        ip_box->TextAlign = HorizontalAlignment::Center;
        Add(top, ip_box, 12, 4, 226, 21, T | L | R);
        port_box = MakeText("9090", 4);
        port_box->TextAlign = HorizontalAlignment::Center;
        Add(top, port_box, 243, 4, 43, 21, T | R);
        send_payload_btn = MakeButton("Send Payload", ON(send_payload_btn_Click));
        Add(top, send_payload_btn, 12, 31, 88, 25, T | L);
        connect_btn = MakeButton("Connect", ON(connect_btn_Click));
        Add(top, connect_btn, 104, 31, 88, 25, T | L);
        disconnect_btn = MakeButton("Disconnect", ON(disconnect_btn_Click));
        disconnect_btn->Enabled = false;
        Add(top, disconnect_btn, 196, 31, 90, 25, T | R);
        processes_comboBox = MakeCombo();
        processes_comboBox->SelectedIndexChanged += ON(processes_comboBox_SelectedIndexChanged);
        Add(top, processes_comboBox, 12, 61, 274, 21, T | L | R);
        get_processes_btn = MakeButton("Refresh", ON(get_processes_btn_Click));
        Add(top, get_processes_btn, 12, 89, 64, 25, T | L);
        pause_btn = MakeButton("Pause", ON(pause_btn_Click));
        Add(top, pause_btn, 82, 89, 64, 25, T | L);
        resume_btn = MakeButton("Resume", ON(resume_btn_Click));
        Add(top, resume_btn, 152, 89, 64, 25, T | R);
        kill_btn = MakeButton("Kill", ON(kill_btn_Click));
        Add(top, kill_btn, 222, 89, 64, 25, T | R);

        status_label = MakeLabel("Disconnected", Color::Red);
        Add(top, status_label, 12, 146, 100, 16, T | L);
        Add(top, MakeButton("Disassembler", ON(disassembler_btn_Click)), 12, 117, 274, 25, T | L | R);

        // Scan panel: section list, counters and filter
        section_list_box = gcnew CheckedListBox();
        section_list_box->CheckOnClick = true;
        section_list_box->HorizontalScrollbar = true;
        section_list_box->ItemCheck += gcnew ItemCheckEventHandler(this, &MainForm::section_list_box_ItemCheck);
        section_list_menu = gcnew System::Windows::Forms::ContextMenuStrip(components);
        Item(section_list_menu, "Hex Editor", ON(sectionView_Click));
        Item(section_list_menu, "Dump", ON(sectionDump_Click));
        section_list_menu->Opening += gcnew CancelEventHandler(this, &MainForm::section_menu_Opening);
        section_list_box->MouseDown += gcnew MouseEventHandler(this, &MainForm::section_list_box_MouseDown);
        section_list_box->ContextMenuStrip = section_list_menu;
        Add(scan, section_list_box, 12, 3, 274, 148, T | B | L | R);

        Add(scan, MakeLabel("Selected:", Color::Black), 12, 160, 52, 12, B | L);
        selected_label = MakeLabel("0", Color::Black);
        selected_label->AutoSize = false;
        selected_label->BorderStyle = BorderStyle::FixedSingle;
        selected_label->TextAlign = System::Drawing::ContentAlignment::MiddleRight;
        Add(scan, selected_label, 68, 157, 66, 19, B | L);
        Add(scan, MakeLabel("Total:", Color::Black), 148, 160, 36, 12, B | L);
        total_label = MakeLabel("0", Color::Black);
        total_label->AutoSize = false;
        total_label->BorderStyle = BorderStyle::FixedSingle;
        total_label->TextAlign = System::Drawing::ContentAlignment::MiddleRight;
        Add(scan, total_label, 188, 157, 98, 19, B | L | R);

        select_all = MakeCheck("Select All");
        select_all->Click += ON(select_all_check_box_Click);
        Add(scan, select_all, 12, 184, 84, 16, B | L);
        filter_box = MakeCheck("Filter");
        filter_box->CheckedChanged += ON(filter_Changed);
        Add(scan, filter_box, 104, 184, 56, 16, B | L);
        filter_text = MakeText("anon, exe, Game, dlmalloc", 200);
        filter_text->TextChanged += ON(filter_Changed);
        Add(scan, filter_text, 188, 181, 98, 21, B | L | R);

        alignment_box = MakeCheck("Alignment");
        alignment_box->Checked = true;
        Add(scan, alignment_box, 12, 210, 78, 16, B | L);

        // Three states, as in Cheat Engine. Set before the handlers so no rebuild runs here.
        writable_box = MakeCheck("Writable");
        writable_box->ThreeState = true;
        writable_box->CheckState = CheckState::Checked;
        writable_box->CheckStateChanged += ON(filter_Changed);
        Add(scan, writable_box, 104, 210, 72, 16, B | L);
        executable_box = MakeCheck("Executable");
        executable_box->ThreeState = true;
        executable_box->CheckState = CheckState::Indeterminate;
        executable_box->CheckStateChanged += ON(filter_Changed);
        Add(scan, executable_box, 188, 210, 84, 16, B | L);
        System::Windows::Forms::ToolTip^ tips = gcnew System::Windows::Forms::ToolTip(components);
        tips->AutoPopDelay = 15000;
        tips->SetToolTip(writable_box, "Unchecked:\nDo not scan writable memory\n\n"
            "Checked:\nOnly scan writable memory\n\nGray:\nDon't care if it's writable memory or not");
        tips->SetToolTip(executable_box, "Unchecked:\nDo not scan executable memory\n\n"
            "Checked:\nOnly scan executable memory\n\nGray:\nDon't care if it's executable memory or not");

        live_cheats_box = MakeCheck("Live Cheats");
        Add(scan, live_cheats_box, 12, 232, 84, 16, B | L);
        auto_pause_box = MakeCheck("Auto pause");
        Add(scan, auto_pause_box, 104, 232, 82, 16, B | L);
        fast_box = MakeCheck("Fast Scan");
        fast_box->Checked = true;
        Add(scan, fast_box, 188, 232, 84, 16, B | L);

        // Value row
        Add(scan, MakeLabel("Value:", Color::Black), 12, 260, 41, 12, B | L);
        value_label = MakeLabel("Value:", Color::Black);
        Add(scan, value_label, 186, 260, 41, 12, B | R);
        hex_box = MakeCheck("Hex");
        Add(scan, hex_box, 240, 283, 42, 16, B | R);
        value_box = MakeText("0", 500);
        Add(scan, value_box, 12, 281, 224, 21, B | L);
        and_label = MakeLabel("and", Color::Black);
        Add(scan, and_label, 160, 284, 23, 12, B | R);
        value_1_box = MakeText("0", 31);
        Add(scan, value_1_box, 186, 281, 100, 21, B | R);
        value_box->Leave += ON(search_box_Leave);
        value_1_box->Leave += ON(search_box_Leave);
        hex_box->CheckedChanged += ON(hex_box_CheckedChanged);

        // Type and compare side by side
        valueTypeList = MakeCombo();
        valueTypeList->Enabled = false;
        valueTypeList->SelectedIndexChanged += ON(valueTypeList_SelectedIndexChanged);
        Add(scan, valueTypeList, 12, 312, 114, 21, B | L);
        compareTypeList = MakeCombo();
        compareTypeList->Enabled = false;
        compareTypeList->SelectedIndexChanged += ON(compareList_SelectedIndexChanged);
        Add(scan, compareTypeList, 130, 312, 156, 21, B | L | R);

        // Scan buttons in one row
        new_scan_btn = MakeButton("", ON(new_scan_btn_Click));
        new_scan_btn->Enabled = false;
        Add(scan, new_scan_btn, 12, 342, 133, 26, B | L);
        next_scan_btn = MakeButton("", ON(next_scan_btn_Click));
        next_scan_btn->Enabled = false;
        Add(scan, next_scan_btn, 151, 342, 135, 26, B | L | R);
        // The redundant bottom-right refresh button was removed from the UI.
        // Keep its handler state object for the existing optional refresh workflow.
        refresh_btn = MakeButton("", ON(refresh_Click));
        refresh_btn->Visible = false;

        progressBar = gcnew ProgressBar();
        Add(scan, progressBar, 12, 380, 232, 20, B | L | R);
        percent_label = MakeLabel("0%", Color::Black);
        percent_label->AutoSize = false;
        percent_label->TextAlign = System::Drawing::ContentAlignment::MiddleCenter;
        Add(scan, percent_label, 248, 380, 38, 20, B | R);
        scan_time_label = MakeLabel("Scan time:", Color::Black);
        Add(scan, scan_time_label, 12, 408, 274, 12, B | L | R);
        msg = MakeLabel("", Color::Red);
        msg->AutoSize = false;   // long messages wrap onto a second line
        Add(scan, msg, 12, 426, 274, 34, B | L | R);

        // Dialogs, workers and the lock timer
        save_file_dialog = gcnew SaveFileDialog();
        open_file_dialog = gcnew OpenFileDialog();

        new_scan_worker = MakeWorker(
            gcnew DoWorkEventHandler(this, &MainForm::new_scan_worker_DoWork),
            gcnew ProgressChangedEventHandler(this, &MainForm::new_scan_worker_ProgressChanged),
            gcnew RunWorkerCompletedEventHandler(this, &MainForm::new_scan_worker_RunWorkerCompleted));
        next_scan_worker = MakeWorker(
            gcnew DoWorkEventHandler(this, &MainForm::next_scan_worker_DoWork),
            gcnew ProgressChangedEventHandler(this, &MainForm::update_result_list_worker_ProgressChanged),
            gcnew RunWorkerCompletedEventHandler(this, &MainForm::next_scan_worker_RunWorkerCompleted));
        update_result_list_worker = MakeWorker(
            gcnew DoWorkEventHandler(this, &MainForm::update_result_list_worker_DoWork),
            gcnew ProgressChangedEventHandler(this, &MainForm::update_result_list_worker_ProgressChanged),
            gcnew RunWorkerCompletedEventHandler(this, &MainForm::update_result_list_worker_RunWorkerCompleted));

        System::Windows::Forms::Timer^ live_timer = gcnew System::Windows::Forms::Timer(components);
        live_timer->Interval = 1000;
        live_timer->Tick += ON(live_cheats_Tick);
        live_timer->Enabled = true;

        System::Windows::Forms::Timer^ refresh_lock = gcnew System::Windows::Forms::Timer(components);
        refresh_lock->Interval = 500;
        refresh_lock->Tick += ON(refresh_lock_Tick);
        refresh_lock->Enabled = true;

        System::Windows::Forms::Timer^ result_values = gcnew System::Windows::Forms::Timer(components);
        result_values->Interval = 1000;
        result_values->Tick += ON(result_values_Tick);
        result_values->Enabled = true;

        connection_worker = gcnew BackgroundWorker();
        connection_worker->WorkerSupportsCancellation = true;
        connection_worker->DoWork += gcnew DoWorkEventHandler(this, &MainForm::connection_worker_DoWork);
        connection_worker->RunWorkerCompleted +=
            gcnew RunWorkerCompletedEventHandler(this, &MainForm::connection_worker_Completed);
        System::Windows::Forms::Timer^ connection_timer = gcnew System::Windows::Forms::Timer(components);
        connection_timer->Interval = 3000;
        connection_timer->Tick += ON(connection_timer_Tick);
        connection_timer->Enabled = true;

        payload_worker = gcnew BackgroundWorker();
        payload_worker->WorkerReportsProgress = true;
        payload_worker->DoWork += gcnew DoWorkEventHandler(this, &MainForm::payload_worker_DoWork);
        payload_worker->ProgressChanged +=
            gcnew ProgressChangedEventHandler(this, &MainForm::payload_worker_ProgressChanged);
        payload_worker->RunWorkerCompleted +=
            gcnew RunWorkerCompletedEventHandler(this, &MainForm::payload_worker_Completed);

        DoubleBuffered = true;
        FormBorderStyle = System::Windows::Forms::FormBorderStyle::Fixed3D;
        Opacity = 0.99;
        StartPosition = FormStartPosition::CenterScreen;
        Text = "PS4 Cheater";
        // Use the icon embedded in the .exe (app.ico) for the window and taskbar
        Icon = System::Drawing::Icon::ExtractAssociatedIcon(Application::ExecutablePath);
        Load += ON(main_Load);
        FormClosing += gcnew FormClosingEventHandler(this, &MainForm::main_FormClosing);
        Theme::Apply(this);
        msg->ForeColor = Color::Firebrick;
        status_label->ForeColor = Color::Red;
        ResumeLayout(false);
    }
#undef ON
}
