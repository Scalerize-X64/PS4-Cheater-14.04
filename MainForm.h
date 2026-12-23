#pragma once
#include "CheatList.h"
#include "HexEditor.h"
#include "NewAddress.h"
#include "PointerFinder.h"

namespace PS4_Cheater
{
    using namespace System;
    using namespace System::Collections::Generic;
    using namespace System::ComponentModel;
    using namespace System::Windows::Forms;

    public ref class MainForm : Form
    {
    public:
        MainForm() { InitializeComponent(); }
        ~MainForm() { try { FinishShutdown(); } catch (Exception^) {} delete components; }

        void new_pointer_cheat(UInt64 address, List<long long>^ offsets, String^ type,
            String^ data, bool locked, String^ description);

    private:
        literal int CHEAT_LIST_ADDRESS = 0;
        literal int CHEAT_LIST_TYPE = 1;
        literal int CHEAT_LIST_VALUE = 2;
        literal int CHEAT_LIST_SECTION = 3;
        literal int CHEAT_LIST_LOCK = 4;
        literal int CHEAT_LIST_DESC = 5;
        literal int RESULT_LIST_ADDRESS = 0;
        literal int RESULT_LIST_TYPE = 1;
        literal int RESULT_LIST_VALUE = 2;
        literal int RESULT_LIST_PREVIOUS = 3;
        literal int RESULT_LIST_HEX = 4;
        literal int RESULT_LIST_SECTION = 5;
        bool resultReadFailed;
        void result_values_Tick(Object^ sender, EventArgs^ e);
        literal int DEBUG_SERVER_PORT = 744;

        // The results of one section, and where they start in the list
        ref class ResultRange
        {
        public:
            PS4_Cheater::ResultList^ List;
            UInt64 Start;
            String^ Section;
            int First;
        };

        ref class WorkerReturn
        {
        public:
            List<ResultRange^>^ Ranges;
            int Shown;
            array<bool>^ SectionChecks;
            UInt64 Results;
        };

        // The list is virtual: rows are built only when Windows asks to draw them
        literal int MAX_ROWS = 100000000;    // the most a Windows list can hold
        literal int MAX_ADD = 1000;          // cheats added in one go
        List<ResultRange^>^ resultRanges = gcnew List<ResultRange^>();
        Dictionary<int, ListViewItem^>^ resultRows = gcnew Dictionary<int, ListViewItem^>();
        int resultRowCount;
        [System::Runtime::InteropServices::DllImport("user32.dll", EntryPoint = "SendMessage")]
        static IntPtr ListMessage(IntPtr window, int message, IntPtr w, IntPtr l);
        ListViewItem^ ResultRow(int index);
        void ClearResults();
        void result_list_view_RetrieveItem(Object^ sender, RetrieveVirtualItemEventArgs^ e);
        void result_list_view_Resize(Object^ sender, EventArgs^ e);

        // One per reader thread; replaces the C# lambdas
        ref class ScanTask
        {
        public:
            MainForm^ Owner;
            BackgroundWorker^ Worker;
            String^ Value0;
            String^ Value1;
            int Id;
            bool IsNew;
            bool IsHex;
            UInt64 Total;
            void Run() { Owner->ScanSections(this); }
        };

        ProcessManager^ processManager = gcnew ProcessManager();
        MemoryHelper^ memoryHelper = gcnew MemoryHelper(true, 0);
        CheatList^ cheatList = gcnew CheatList();
        long long processedLength;
        long long progressLastReportTicks;

        // Controls (created in MainFormLayout.cpp)
        System::ComponentModel::Container^ components;
        Button^ new_scan_btn; Button^ refresh_btn; Button^ next_scan_btn;
        Button^ get_processes_btn; Button^ send_payload_btn; Button^ connect_btn; Button^ disconnect_btn;
        ComboBox^ valueTypeList; ComboBox^ compareTypeList;
        ComboBox^ processes_comboBox;
        TextBox^ ip_box; TextBox^ port_box; TextBox^ value_box; TextBox^ value_1_box;
        Label^ value_label; Label^ and_label; Label^ msg; Label^ status_label;
        Button^ pause_btn; Button^ resume_btn; Button^ kill_btn;
        Label^ selected_label; Label^ total_label; Label^ percent_label; Label^ scan_time_label;
        CheckBox^ filter_box; TextBox^ filter_text; CheckBox^ live_cheats_box; CheckBox^ auto_pause_box;
        List<int>^ visibleSections = gcnew List<int>();   // list row -> section index
        bool updatingList;
        bool pausedByScan;
        bool connectedToPS4;
        bool updatingProcessList;
        bool closing;
        bool shutdownFinalized;
        String^ scanValue0;
        String^ scanValue1;
        bool scanIsHex;
        bool scanFast;
        System::Diagnostics::Stopwatch^ scanClock = gcnew System::Diagnostics::Stopwatch();
        BackgroundWorker^ connection_worker; BackgroundWorker^ payload_worker;
        CheckBox^ alignment_box; CheckBox^ writable_box; CheckBox^ executable_box; CheckBox^ fast_box; CheckBox^ hex_box; CheckBox^ select_all;
        CheckedListBox^ section_list_box;
        System::Windows::Forms::ContextMenuStrip^ section_list_menu;
        ListView^ result_list_view;
        DataGridView^ cheat_list_view;
        ToolStripItem^ cheat_edit_item;
        ToolStripItem^ cheat_hex_item;
        ToolStripItem^ cheat_find_item;
        ToolStripItem^ result_hex_item;
        ToolStripItem^ cheat_asm_item;
        ToolStripItem^ result_asm_item;
        ProgressBar^ progressBar;
        SaveFileDialog^ save_file_dialog; OpenFileDialog^ open_file_dialog;
        BackgroundWorker^ new_scan_worker; BackgroundWorker^ next_scan_worker;
        BackgroundWorker^ update_result_list_worker;

        void InitializeComponent();

        void main_Load(Object^ sender, EventArgs^ e);
        void EnlargeWindow();
        void main_FormClosing(Object^ sender, FormClosingEventArgs^ e);
        bool WorkersBusy();
        void TryFinishClose();
        void FinishShutdown();
        void SetButtons(bool enabled);
        void new_scan_btn_Click(Object^ sender, EventArgs^ e);
        void refresh_Click(Object^ sender, EventArgs^ e);
        void next_scan_btn_Click(Object^ sender, EventArgs^ e);
        void select_all_check_box_Click(Object^ sender, EventArgs^ e);

        bool UpdateResultListView(BackgroundWorker^ worker, bool refresh, int start, float percent);
        void UpdateResultListUi(WorkerReturn^ ret);
        void RunScan(BackgroundWorker^ worker, bool isNew, DoWorkEventArgs^ e);
        void ScanSections(ScanTask^ task);
        void RunFastScan(BackgroundWorker^ worker, bool isNew);
        void new_scan_worker_DoWork(Object^ sender, DoWorkEventArgs^ e);
        void next_scan_worker_DoWork(Object^ sender, DoWorkEventArgs^ e);
        void update_result_list_worker_DoWork(Object^ sender, DoWorkEventArgs^ e);
        void new_scan_worker_ProgressChanged(Object^ sender, ProgressChangedEventArgs^ e);
        void update_result_list_worker_ProgressChanged(Object^ sender, ProgressChangedEventArgs^ e);
        void new_scan_worker_RunWorkerCompleted(Object^ sender, RunWorkerCompletedEventArgs^ e);
        void next_scan_worker_RunWorkerCompleted(Object^ sender, RunWorkerCompletedEventArgs^ e);
        void update_result_list_worker_RunWorkerCompleted(Object^ sender, RunWorkerCompletedEventArgs^ e);
        void FinishWork(RunWorkerCompletedEventArgs^ e);

        void dump_dialog(int sectionID);
        void OpenHexEditor(UInt64 address);
        UInt64 SelectedResultAddress();
        void result_list_view_hex_item_Click(Object^ sender, EventArgs^ e);
        void sectionView_Click(Object^ sender, EventArgs^ e);
        void sectionDump_Click(Object^ sender, EventArgs^ e);
        void section_list_box_ItemCheck(Object^ sender, ItemCheckEventArgs^ e);

        void AddCheatRow(Cheat^ cheat);
        void new_data_cheat(UInt64 address, String^ type, String^ data, bool locked, String^ description);
        void AddToCheatList(ListViewItem^ item);
        void result_list_view_DoubleClick(Object^ sender, EventArgs^ e);
        void result_list_view_add_to_cheat_list_Click(Object^ sender, EventArgs^ e);
        void WriteCheat(int row);
        void edit_cheat_value_Click(Object^ sender, EventArgs^ e);
        void ReportProgressIfDue(BackgroundWorker^ worker, int percent);
        void SetLock(bool locked);
        void cheat_list_view_CellEndEdit(Object^ sender, DataGridViewCellEventArgs^ e);
        void cheat_list_view_CellClick(Object^ sender, DataGridViewCellEventArgs^ e);
        void cheat_list_view_RowsRemoved(Object^ sender, DataGridViewRowsRemovedEventArgs^ e);
        void add_address_btn_Click(Object^ sender, EventArgs^ e);
        void save_address_btn_Click(Object^ sender, EventArgs^ e);
        void load_address_btn_Click(Object^ sender, EventArgs^ e);
        void refresh_cheat_list_Click(Object^ sender, EventArgs^ e);
        void refresh_lock_Tick(Object^ sender, EventArgs^ e);
        void cheat_list_item_delete_Click(Object^ sender, EventArgs^ e);
        void cheat_list_item_lock_Click(Object^ sender, EventArgs^ e);
        void cheat_list_time_unlock_Click(Object^ sender, EventArgs^ e);
        void cheat_list_item_hex_view_Click(Object^ sender, EventArgs^ e);
        void cheat_list_item_edit_Click(Object^ sender, EventArgs^ e);
        void cheat_list_view_MouseDown(Object^ sender, MouseEventArgs^ e);
        void cheat_list_view_CellMouseDoubleClick(Object^ sender, DataGridViewCellMouseEventArgs^ e);
        void section_list_box_MouseDown(Object^ sender, MouseEventArgs^ e);
        void section_menu_Opening(Object^ sender, CancelEventArgs^ e);
        void result_menu_Opening(Object^ sender, CancelEventArgs^ e);
        void cheat_menu_Opening(Object^ sender, CancelEventArgs^ e);
        void OpenCheatEditor();
        bool MultipleAddressesSelected();
        void NormalizeSearchBox(TextBox^ box);
        void ConvertSearchBox(TextBox^ box);
        void search_box_Leave(Object^ sender, EventArgs^ e);
        void hex_box_CheckedChanged(Object^ sender, EventArgs^ e);
        List<DataGridViewRow^>^ GetSelectedCheatRows();
        void cheat_list_item_find_pointer_Click(Object^ sender, EventArgs^ e);

        void processes_comboBox_SelectedIndexChanged(Object^ sender, EventArgs^ e);
        void get_processes_btn_Click(Object^ sender, EventArgs^ e);
        void connect_btn_Click(Object^ sender, EventArgs^ e);
        void disconnect_btn_Click(Object^ sender, EventArgs^ e);
        bool LoadProcessList();
        void SetConnected(bool connected);
        void pause_btn_Click(Object^ sender, EventArgs^ e);
        void resume_btn_Click(Object^ sender, EventArgs^ e);
        void kill_btn_Click(Object^ sender, EventArgs^ e);
        void disassembler_btn_Click(Object^ sender, EventArgs^ e);
        void result_list_view_disassemble_Click(Object^ sender, EventArgs^ e);
        void cheat_list_item_disassemble_Click(Object^ sender, EventArgs^ e);
        void OpenDisassembler(UInt64 address);   // 0 = leave the listing as it is
        void disassembler_Killed(Object^ sender, EventArgs^ e);
        Form^ disassembler;
        void RebuildSectionList();
        void UpdateCounts();
        void filter_Changed(Object^ sender, EventArgs^ e);
        static bool ProtectionMatches(CheckBox^ box, bool has);
        void SetProgress(int percent);
        void ScanStarted();
        void ScanFinished();
        bool RefreshCheatValues();
        void live_cheats_Tick(Object^ sender, EventArgs^ e);
        void connection_timer_Tick(Object^ sender, EventArgs^ e);
        void connection_worker_DoWork(Object^ sender, DoWorkEventArgs^ e);
        void connection_worker_Completed(Object^ sender, RunWorkerCompletedEventArgs^ e);
        static void SendPayload(String^ ip, String^ path, int port);
        static String^ FindNgPayload();
        static bool WaitForDebugServer(String^ ip, int port, int timeoutMs);
        void send_payload_btn_Click(Object^ sender, EventArgs^ e);
        void payload_worker_DoWork(Object^ sender, DoWorkEventArgs^ e);
        void payload_worker_ProgressChanged(Object^ sender, ProgressChangedEventArgs^ e);
        void payload_worker_Completed(Object^ sender, RunWorkerCompletedEventArgs^ e);

        void InitCompareTypeList(bool firstScan);
        void valueTypeList_SelectedIndexChanged(Object^ sender, EventArgs^ e);
        void compareList_SelectedIndexChanged(Object^ sender, EventArgs^ e);
    };
}
