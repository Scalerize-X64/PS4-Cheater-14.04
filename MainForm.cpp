#include "MainForm.h"
#include "Theme.h"
#include "Disassembler.h"

using namespace System;
using namespace System::Collections::Generic;
using namespace System::ComponentModel;
using namespace System::Drawing;
using namespace System::Globalization;
using namespace System::IO;
using namespace System::Net;
using namespace System::Net::Sockets;
using namespace System::Threading;
using namespace System::Threading::Tasks;
using namespace System::Windows::Forms;
using namespace libdebug;

namespace PS4_Cheater
{
    // Menu actions work on a selection, so they are greyed out without one
    static void EnableItems(Object^ menu, bool enabled)
    {
        for each (ToolStripItem^ item in safe_cast<System::Windows::Forms::ContextMenuStrip^>(menu)->Items)
            item->Enabled = enabled;
    }

    // Separate managed helper: C++/CLI does not allow local lambdas inside
    // managed member functions, so the timer callback lives on this class.
    ref class CheatCellFlash sealed
    {
    private:
        System::Windows::Forms::Timer^ timer;
        DataGridViewCell^ cell;

    public:
        CheatCellFlash(DataGridViewCell^ target)
        {
            cell = target;
            timer = gcnew System::Windows::Forms::Timer();
            timer->Interval = 200;
            timer->Tick += gcnew EventHandler(this, &CheatCellFlash::OnTick);
            if (cell != nullptr)
                cell->Style->ForeColor = Color::Red;
            timer->Start();
        }

        void OnTick(Object^, EventArgs^)
        {
            timer->Stop();
            if (cell != nullptr)
                cell->Style->ForeColor = Color::Black;
            delete timer;
            timer = nullptr;
        }
    };

    static void FlashCheatCell(DataGridViewCell^ cell)
    {
        if (cell != nullptr)
            gcnew CheatCellFlash(cell);
    }

    static UInt64 ParseHex(Object^ text)
    {
        return NumberText::ParseAddress(safe_cast<String^>(text));
    }

    static void ShowError(Exception^ e)
    {
        MessageBox::Show(e->Message, e->Source, MessageBoxButtons::OK, MessageBoxIcon::Hand);
    }

    // Spaces a row of buttons evenly between two edges
    static void SpreadRow(array<Button^>^ buttons, int left, int right)
    {
        const int gap = 6;
        int width = (right - left - gap * (buttons->Length - 1)) / buttons->Length;
        for (int i = 0; i < buttons->Length; ++i)
        {
            buttons[i]->Left = left + i * (width + gap);
            buttons[i]->Width = i == buttons->Length - 1 ? right - buttons[i]->Left : width;
        }
    }

    void MainForm::EnlargeWindow()
    {
        System::Drawing::Rectangle screen = Screen::FromControl(this)->WorkingArea;
        ClientSize = System::Drawing::Size(
            Math::Min((int)(ClientSize.Width * 1.2), screen.Width - 16),
            Math::Min((int)(ClientSize.Height * 1.2), screen.Height - 40));
        CenterToScreen();

        // Buttons that do not stretch with the window are spread over the new width
        int edge = port_box->Right;
        SpreadRow(gcnew array<Button^>{ send_payload_btn, connect_btn, disconnect_btn }, ip_box->Left, edge);
        SpreadRow(gcnew array<Button^>{ get_processes_btn, pause_btn, resume_btn, kill_btn }, ip_box->Left, edge);
        SpreadRow(gcnew array<Button^>{ new_scan_btn, next_scan_btn }, new_scan_btn->Left, value_1_box->Right);
    }

    void MainForm::main_Load(Object^, EventArgs^)
    {
        EnlargeWindow();
        valueTypeList->Items->AddRange(CONSTANT::SEARCH_VALUE_TYPE);
        valueTypeList->SelectedIndex = 2;

        String^ port = Config::getSetting("port");
        String^ ip = Config::getSetting("ip");

        Util::Version = 1404;

        if (!String::IsNullOrEmpty(ip)) ip_box->Text = ip;
        if (!String::IsNullOrEmpty(port)) port_box->Text = port;

        next_scan_btn->Text = CONSTANT::NEXT_SCAN;
        new_scan_btn->Text = CONSTANT::FIRST_SCAN;
        refresh_btn->Text = CONSTANT::REFRESH;

        // Display scaling moves controls but not the splitter, so fit it to the label here
        SplitContainer^ right = safe_cast<SplitContainer^>(status_label->Parent->Parent);
        right->SplitterDistance = status_label->Bottom + 4;

        SetConnected(false);
    }

    bool MainForm::WorkersBusy()
    {
        return (new_scan_worker != nullptr && new_scan_worker->IsBusy)
            || (next_scan_worker != nullptr && next_scan_worker->IsBusy)
            || (update_result_list_worker != nullptr && update_result_list_worker->IsBusy)
            || (connection_worker != nullptr && connection_worker->IsBusy)
            || (payload_worker != nullptr && payload_worker->IsBusy);
    }

    void MainForm::FinishShutdown()
    {
        if (shutdownFinalized) return;
        shutdownFinalized = true;
        try { MemoryHelper::Disconnect(); }
        catch (Exception^) {}
        try
        {
            Config::updateSetting("ps4 version", "14.04");
            if (!String::IsNullOrWhiteSpace(ip_box->Text)) Config::updateSetting("ip", ip_box->Text);
            if (!String::IsNullOrWhiteSpace(port_box->Text)) Config::updateSetting("port", port_box->Text);
        }
        catch (Exception^) {}
    }

    void MainForm::TryFinishClose()
    {
        if (!closing || WorkersBusy()) return;
        Close();
    }

    void MainForm::main_FormClosing(Object^, FormClosingEventArgs^ e)
    {
        if (!closing)
        {
            closing = true;
            if (new_scan_worker->IsBusy) new_scan_worker->CancelAsync();
            if (next_scan_worker->IsBusy) next_scan_worker->CancelAsync();
            if (update_result_list_worker->IsBusy) update_result_list_worker->CancelAsync();
            if (connection_worker->IsBusy) connection_worker->CancelAsync();
        }

        if (WorkersBusy())
        {
            e->Cancel = true;
            msg->ForeColor = Color::DarkOrange;
            msg->Text = "Finishing background work before closing...";
            return;
        }

        FinishShutdown();
    }

    void MainForm::SetButtons(bool enabled)
    {
        new_scan_btn->Enabled = enabled && connectedToPS4;
        refresh_btn->Enabled = enabled && connectedToPS4;
        next_scan_btn->Enabled = enabled && connectedToPS4;
        processes_comboBox->Enabled = enabled && connectedToPS4;
        get_processes_btn->Enabled = enabled && connectedToPS4;
        section_list_menu->Enabled = enabled && connectedToPS4;
        section_list_box->Enabled = enabled && connectedToPS4;
        compareTypeList->Enabled = enabled && connectedToPS4;
        valueTypeList->Enabled = enabled && connectedToPS4;
        disconnect_btn->Enabled = enabled && connectedToPS4;
        connect_btn->Enabled = enabled;
    }

    void MainForm::new_scan_btn_Click(Object^, EventArgs^)
    {
        try
        {
            if (new_scan_btn->Text == CONSTANT::FIRST_SCAN)
            {
                UInt64 kb = processManager->MappedSectionList->TotalMemorySize / 1024;

                if (!connectedToPS4 || processes_comboBox->SelectedIndex < 0)
                    throw gcnew InvalidOperationException("Connect to the PS4 and select a process first.");
                String^ selectedType = safe_cast<String^>(valueTypeList->SelectedItem);
                ScanValueType scanType = MemoryHelper::GetValueTypeByString(selectedType);
                NormalizeSearchBox(value_box);
                NormalizeSearchBox(value_1_box);
                int inputLength = value_box->Text->Length;
                if (scanType == ScanValueType::STRING_TYPE)
                    inputLength = System::Text::Encoding::Default->GetByteCount(value_box->Text);
                else if (scanType == ScanValueType::HEX_TYPE)
                    inputLength = NumberText::ParseBytes(value_box->Text)->Length * 2;
                memoryHelper->InitMemoryHandler(selectedType,
                    safe_cast<String^>(compareTypeList->SelectedItem), alignment_box->Checked, inputLength);
                scanValue0 = value_box->Text;
                scanValue1 = value_1_box->Text;
                scanIsHex = hex_box->Checked;
                scanFast = fast_box->Checked;
                if (memoryHelper->Length <= 0)
                    throw gcnew FormatException("Enter a value so the scanner knows how many bytes to search.");
                if (memoryHelper->ParseFirstValue)
                {
                    MemoryHelper::StringToBytesHandler^ parser = scanIsHex ? memoryHelper->HexStringToBytes : memoryHelper->StringToBytes;
                    if (String::IsNullOrWhiteSpace(scanValue0) || parser == nullptr || parser(scanValue0)->Length != memoryHelper->Length)
                        throw gcnew FormatException("Enter a valid first value for the selected data type.");
                }
                if (memoryHelper->ParseSecondValue)
                {
                    MemoryHelper::StringToBytesHandler^ parser = scanIsHex ? memoryHelper->HexStringToBytes : memoryHelper->StringToBytes;
                    if (String::IsNullOrWhiteSpace(scanValue1) || parser == nullptr || parser(scanValue1)->Length != memoryHelper->Length)
                        throw gcnew FormatException("Enter a valid second value for the selected data type.");
                }

                SetButtons(false);
                new_scan_btn->Enabled = true;
                valueTypeList->Enabled = false;
                alignment_box->Enabled = false;
                filter_box->Enabled = false;
                select_all->Enabled = false;
                hex_box->Enabled = false;
                writable_box->Enabled = false;
                executable_box->Enabled = false;
                ScanStarted();
                new_scan_worker->RunWorkerAsync();
                new_scan_btn->Text = CONSTANT::STOP;
            }
            else if (new_scan_btn->Text == CONSTANT::NEW_SCAN)
            {
                valueTypeList->Enabled = true;
                compareTypeList->Enabled = true;
                alignment_box->Enabled = true;
				filter_box->Enabled = true;
                select_all->Enabled = true;
                hex_box->Enabled = true;
                writable_box->Enabled = true;
                executable_box->Enabled = true;
                refresh_btn->Enabled = false;
                next_scan_btn->Enabled = false;
                new_scan_btn->Text = CONSTANT::FIRST_SCAN;
                ClearResults();
                processManager->MappedSectionList->ClearResultList();
                InitCompareTypeList(true);
            }
            else if (new_scan_btn->Text == CONSTANT::STOP)
                new_scan_worker->CancelAsync();
        }
        catch (Exception^ e) { MessageBox::Show(e->Message); }
    }

    void MainForm::refresh_Click(Object^, EventArgs^)
    {
        if (!connectedToPS4) return;
        try
        {
            if (refresh_btn->Text == CONSTANT::REFRESH)
            {
                SetButtons(false);
                refresh_btn->Enabled = true;
                refresh_btn->Text = CONSTANT::STOP;
                update_result_list_worker->RunWorkerAsync();
            }
            else if (refresh_btn->Text == CONSTANT::STOP)
                update_result_list_worker->CancelAsync();
        }
        catch (Exception^ e) { MessageBox::Show(e->Message); }
    }

    void MainForm::next_scan_btn_Click(Object^, EventArgs^)
    {
        if (!connectedToPS4) return;
        try
        {
            if (next_scan_btn->Text == CONSTANT::NEXT_SCAN)
            {
                if (!connectedToPS4 || processes_comboBox->SelectedIndex < 0)
                    throw gcnew InvalidOperationException("Connect to the PS4 and select a process first.");
                NormalizeSearchBox(value_box);
                NormalizeSearchBox(value_1_box);
                scanValue0 = value_box->Text;
                scanValue1 = value_1_box->Text;
                scanIsHex = hex_box->Checked;
                scanFast = fast_box->Checked;
                memoryHelper->InitNextScanMemoryHandler(safe_cast<String^>(compareTypeList->SelectedItem));
                if (memoryHelper->Length <= 0)
                    throw gcnew InvalidOperationException("The selected scan value has an invalid length.");
                if (memoryHelper->ParseFirstValue)
                {
                    MemoryHelper::StringToBytesHandler^ parser = scanIsHex ? memoryHelper->HexStringToBytes : memoryHelper->StringToBytes;
                    if (String::IsNullOrWhiteSpace(scanValue0) || parser == nullptr || parser(scanValue0)->Length != memoryHelper->Length)
                        throw gcnew FormatException("Enter a valid first value for the selected data type.");
                }
                if (memoryHelper->ParseSecondValue)
                {
                    MemoryHelper::StringToBytesHandler^ parser = scanIsHex ? memoryHelper->HexStringToBytes : memoryHelper->StringToBytes;
                    if (String::IsNullOrWhiteSpace(scanValue1) || parser == nullptr || parser(scanValue1)->Length != memoryHelper->Length)
                        throw gcnew FormatException("Enter a valid second value for the selected data type.");
                }
                SetButtons(false);
                next_scan_btn->Enabled = true;
                next_scan_btn->Text = CONSTANT::STOP;
                ScanStarted();
                next_scan_worker->RunWorkerAsync();
            }
            else if (next_scan_btn->Text == CONSTANT::STOP)
                next_scan_worker->CancelAsync();
        }
        catch (Exception^ e) { MessageBox::Show(e->Message); }
    }

    void MainForm::select_all_check_box_Click(Object^, EventArgs^)
    {
        bool check = select_all->Checked;
        for (int i = 0; i < section_list_box->Items->Count; ++i)
            section_list_box->SetItemChecked(i, check);
    }

    // Shows hex input with its 0x prefix. Text that does not parse is left for the scan to report.
    void MainForm::NormalizeSearchBox(TextBox^ box)
    {
        String^ type = safe_cast<String^>(valueTypeList->SelectedItem);
        if (type == nullptr || type == CONSTANT::BYTE_STRING_TYPE) return;
        String^ text = NumberText::Clean(box->Text);
        if (text->Length == 0) return;
        if (type == CONSTANT::BYTE_HEX_TYPE)
        {
            try { box->Text = NumberText::Bytes(NumberText::ParseBytes(text)); }
            catch (FormatException^) {}
            return;
        }
        if (!hex_box->Checked && !NumberText::HasHexPrefix(text))
        {
            box->Text = text;
            return;
        }
        bool negative = text->StartsWith("-");
        String^ digits = negative ? text->Substring(1) : text;
        if (digits->StartsWith("0x", StringComparison::OrdinalIgnoreCase)) digits = digits->Substring(2);
        String^ prefix = negative ? "-0x" : "0x";
        box->Text = prefix + digits->ToUpperInvariant();
    }

    // Ticking "Hex" converts the number already in the box, so its value does not change
    void MainForm::ConvertSearchBox(TextBox^ box)
    {
        String^ type = safe_cast<String^>(valueTypeList->SelectedItem);
        if (type == nullptr || type == CONSTANT::BYTE_STRING_TYPE || type == CONSTANT::BYTE_HEX_TYPE) return;
        if (NumberText::HasHexPrefix(box->Text) == hex_box->Checked) return;
        try
        {
            MemoryHelper^ converter = gcnew MemoryHelper(true, 0);
            converter->InitMemoryHandler(MemoryHelper::GetValueTypeByString(type), CompareType::NONE, false);
            array<Byte>^ bytes = converter->StringToBytes(box->Text);
            box->Text = hex_box->Checked ? converter->BytesToHexString(bytes) : converter->BytesToString(bytes);
        }
        catch (FormatException^) {}
        catch (OverflowException^) {}
    }

    void MainForm::search_box_Leave(Object^ sender, EventArgs^)
    {
        NormalizeSearchBox(safe_cast<TextBox^>(sender));
    }

    void MainForm::hex_box_CheckedChanged(Object^, EventArgs^)
    {
        ConvertSearchBox(value_box);
        ConvertSearchBox(value_1_box);
    }

    bool MainForm::UpdateResultListView(BackgroundWorker^ worker, bool refresh, int start, float percent)
    {
        worker->ReportProgress(start);

        MappedSectionList^ sections = processManager->MappedSectionList;
        WorkerReturn^ ret = gcnew WorkerReturn();
        ret->Ranges = gcnew List<ResultRange^>();
        ret->SectionChecks = gcnew array<bool>(sections->Count);
        ret->Results = sections->TotalResultCount();

        for (int idx = 0; idx < sections->Count; ++idx)
        {
            if (worker->CancellationPending) return false;
            MappedSection^ section = sections[idx];
            ResultList^ results = section->ResultList;
            if (results == nullptr || !section->Check) continue;

            ret->SectionChecks[idx] = results->Count > 0;
            if (results->Count == 0 || ret->Shown >= MAX_ROWS) continue;

            results->BuildIndex();
            ResultRange^ range = gcnew ResultRange();
            range->List = results;
            range->Start = section->Start;
            range->Section = sections->GetSectionName(idx);
            range->First = ret->Shown;
            ret->Ranges->Add(range);
            ret->Shown += Math::Min(results->Count, MAX_ROWS - ret->Shown);
        }
        if (worker->CancellationPending) return false;
        worker->ReportProgress(start + (int)(100 * percent), ret);
        return true;
    }

    // The row for one result, kept so that its live value survives a repaint
    ListViewItem^ MainForm::ResultRow(int index)
    {
        ListViewItem^ item;
        if (resultRows->TryGetValue(index, item)) return item;

        int low = 0, high = resultRanges->Count - 1;
        while (low < high)
        {
            int middle = (low + high + 1) / 2;
            if (resultRanges[middle]->First <= index) low = middle;
            else high = middle - 1;
        }
        ResultRange^ range = resultRanges[low];
        UInt32 offset = 0;
        array<Byte>^ value = nullptr;
        range->List->GetAt(index - range->First, offset, value);

        item = gcnew ListViewItem(NumberText::Address(range->Start + offset));
        item->UseItemStyleForSubItems = false;   // lets a changed value turn red
        item->SubItems->Add(MemoryHelper::GetStringOfValueType(memoryHelper->ValueType));
        item->SubItems->Add(memoryHelper->BytesToString(value));
        item->SubItems->Add(memoryHelper->BytesToString(value));   // previous: as scanned
        item->SubItems->Add(memoryHelper->BytesToHexString(value));
        item->SubItems->Add(range->Section);

        if (resultRows->Count >= 2000) resultRows->Clear();   // only recent rows are worth keeping
        resultRows[index] = item;
        return item;
    }

    void MainForm::result_list_view_Resize(Object^, EventArgs^)
    {
        if (result_list_view == nullptr || result_list_view->Columns->Count < 6)
            return;

        // Keep the first five columns fixed and let Section consume the remaining width.
        int fixedWidth = 0;
        for (int i = 0; i < 5; ++i)
            fixedWidth += result_list_view->Columns[i]->Width;

        int availableWidth = result_list_view->ClientSize.Width - fixedWidth - 4;
        result_list_view->Columns[5]->Width = Math::Max(180, availableWidth);
    }

    void MainForm::result_list_view_RetrieveItem(Object^, RetrieveVirtualItemEventArgs^ e)
    {
        e->Item = ResultRow(e->ItemIndex);
    }

    void MainForm::ClearResults()
    {
        result_list_view->SelectedIndices->Clear();
        result_list_view->VirtualListSize = 0;
        resultRowCount = 0;
        resultRows->Clear();
        resultRanges->Clear();
    }

    void MainForm::UpdateResultListUi(WorkerReturn^ ret)
    {
        ClearResults();
        resultRanges = ret->Ranges;
        resultRowCount = ret->Shown;
        result_list_view->VirtualListSize = resultRowCount;
        result_list_view->Invalidate();
        resultReadFailed = false;

        for (int i = 0; i < section_list_box->Items->Count; ++i)
            section_list_box->SetItemChecked(i, ret->SectionChecks[visibleSections[i]]);

        msg->Text = ret->Results.ToString() + " results";
        if (ret->Results > (UInt64)ret->Shown)
            msg->Text += ", first " + ret->Shown.ToString() + " listed";
    }

    // Re-reads the rows on screen. "Previous" stays as the last scan saw it, which is
    // also what the next scan compares against.
    void MainForm::result_values_Tick(Object^, EventArgs^)
    {
        if (closing || !connectedToPS4 || resultReadFailed || WindowState == FormWindowState::Minimized
            || resultRowCount == 0 || !result_list_view->IsHandleCreated) return;
        if (new_scan_worker->IsBusy || next_scan_worker->IsBusy || update_result_list_worker->IsBusy) return;

        // LVM_GETTOPINDEX and LVM_GETCOUNTPERPAGE; one extra for a partly visible row
        int first = (int)ListMessage(result_list_view->Handle, 0x1027, IntPtr::Zero, IntPtr::Zero).ToInt64();
        int page = (int)ListMessage(result_list_view->Handle, 0x1028, IntPtr::Zero, IntPtr::Zero).ToInt64();
        int end = Math::Min(resultRowCount, first + page + 1);

        int size = memoryHelper->Length;
        try
        {
            for (int i = first; i < end;)
            {
                // Neighbouring results of one section share a read
                UInt64 start = ParseHex(ResultRow(i)->Text), last = start;
                String^ section = ResultRow(i)->SubItems[RESULT_LIST_SECTION]->Text;
                int next = i + 1;
                for (; next < end; ++next)
                {
                    UInt64 address = ParseHex(ResultRow(next)->Text);
                    if (ResultRow(next)->SubItems[RESULT_LIST_SECTION]->Text != section
                        || address - start > 4096) break;
                    last = address;
                }
                array<Byte>^ block = memoryHelper->ReadMemory(start, (int)(last - start) + size);
                for (; i < next; ++i)
                {
                    ListViewItem^ item = ResultRow(i);
                    array<Byte>^ value = gcnew array<Byte>(size);
                    Buffer::BlockCopy(block, (int)(ParseHex(item->Text) - start), value, 0, size);
                    String^ text = memoryHelper->BytesToString(value);
                    ListViewItem::ListViewSubItem^ cell = item->SubItems[RESULT_LIST_VALUE];
                    if (cell->Text == text) continue;
                    cell->Text = text;
                    cell->ForeColor = text == item->SubItems[RESULT_LIST_PREVIOUS]->Text
                        ? result_list_view->ForeColor : Color::Red;
                    item->SubItems[RESULT_LIST_HEX]->Text = memoryHelper->BytesToHexString(value);
                    result_list_view->RedrawItems(i, i, false);
                }
            }
        }
        catch (Exception^ e)
        {
            resultReadFailed = true;   // tried again after the next scan
            msg->ForeColor = Color::Firebrick;
            msg->Text = "Live values stopped: " + e->Message;
        }
    }

    void MainForm::RunScan(BackgroundWorker^ worker, bool isNew, DoWorkEventArgs^ e)
    {
        processedLength = 0;
        Interlocked::Exchange(progressLastReportTicks, System::Diagnostics::Stopwatch::GetTimestamp());
        worker->ReportProgress(0);

        if (scanFast) RunFastScan(worker, isNew);
        else
        {
            array<Task^>^ tasks = gcnew array<Task^>(MemoryHelper::num_threads);
            for (int i = 0; i < tasks->Length; i++)
            {
                ScanTask^ task = gcnew ScanTask();
                task->Owner = this;
                task->Worker = worker;
                task->Value0 = scanValue0;
                task->Value1 = scanValue1;
                task->Id = i;
                task->IsNew = isNew;
                task->IsHex = scanIsHex;
                task->Total = processManager->MappedSectionList->TotalMemorySize + 1;
                tasks[i] = gcnew Task(gcnew Action(task, &ScanTask::Run));
                tasks[i]->Start();
            }
            Task::WaitAll(tasks);
        }

        if (worker->CancellationPending)
        {
            e->Cancel = true;
            return;
        }

        worker->ReportProgress(80);
        if (!UpdateResultListView(worker, false, 80, 0.2f) || worker->CancellationPending)
            e->Cancel = true;
    }

    void MainForm::RunFastScan(BackgroundWorker^ worker, bool isNew)
    {
        FastScanner^ scan = gcnew FastScanner(processManager->MappedSectionList, memoryHelper,
            scanValue0, scanValue1, scanIsHex, isNew, worker);
        scan->Start();
        while (!scan->Wait(200)) ReportProgressIfDue(worker, (int)(scan->Progress * 80));
        scan->Finish();
    }

    void MainForm::ScanSections(ScanTask^ task)
    {
        MappedSectionList^ sections = processManager->MappedSectionList;
        for (int i = task->Id; i < sections->Count; i += MemoryHelper::num_threads)
        {
            if (task->Worker->CancellationPending) break;
            MappedSection^ section = sections[i];
            section->UpdateResultList(processManager, memoryHelper, task->Value0, task->Value1,
                task->IsHex, task->IsNew, task->Id, task->Worker);
            long long done = section->Check
                ? Interlocked::Add(processedLength, (long long)section->Length)
                : Interlocked::Read(processedLength);
            ReportProgressIfDue(task->Worker, (int)(((float)done / task->Total) * 80));
        }
    }

    void MainForm::new_scan_worker_DoWork(Object^, DoWorkEventArgs^ e) { RunScan(new_scan_worker, true, e); }
    void MainForm::next_scan_worker_DoWork(Object^, DoWorkEventArgs^ e) { RunScan(next_scan_worker, false, e); }
    void MainForm::update_result_list_worker_DoWork(Object^, DoWorkEventArgs^ e)
    {
        if (!UpdateResultListView(update_result_list_worker, true, 0, 1.0f))
            e->Cancel = true;
    }

    void MainForm::new_scan_worker_ProgressChanged(Object^, ProgressChangedEventArgs^ e)
    {
        if (e->ProgressPercentage == 0) msg->Text = "Peeking memory...";
        if (e->ProgressPercentage == 80) msg->Text = "Analysing memory...";
        WorkerReturn^ ret = dynamic_cast<WorkerReturn^>(e->UserState);
        if (e->ProgressPercentage == 100 && ret != nullptr) UpdateResultListUi(ret);
        SetProgress(e->ProgressPercentage);
    }

    void MainForm::update_result_list_worker_ProgressChanged(Object^, ProgressChangedEventArgs^ e)
    {
        if (e->ProgressPercentage == 0) msg->Text = "Processing memory...";
        WorkerReturn^ ret = dynamic_cast<WorkerReturn^>(e->UserState);
        if (e->ProgressPercentage == 100 && ret != nullptr) UpdateResultListUi(ret);
        SetProgress(e->ProgressPercentage);
    }

    void MainForm::FinishWork(RunWorkerCompletedEventArgs^ e)
    {
        if (e->Error != nullptr)
        {
            processManager->MappedSectionList->ClearResultList();
            ClearResults();
            msg->Text = e->Error->GetBaseException()->Message;
        }
        else if (e->Cancelled) msg->Text = "Scan cancelled.";
        SetButtons(true);
    }

    void MainForm::new_scan_worker_RunWorkerCompleted(Object^, RunWorkerCompletedEventArgs^ e)
    {
        if (closing) { TryFinishClose(); return; }
        ScanFinished();
        new_scan_btn->Text = CONSTANT::NEW_SCAN;
        InitCompareTypeList(false);
        if (e->Cancelled)
        {
            processManager->MappedSectionList->ClearResultList();
            ClearResults();
        }
        FinishWork(e);
        // Once the first scan succeeds, keep the scan data type and comparison
        // fixed until the user starts a new scan.
        if (!e->Cancelled && e->Error == nullptr)
        {
            valueTypeList->Enabled = false;
            compareTypeList->Enabled = false;
        }
    }

    void MainForm::next_scan_worker_RunWorkerCompleted(Object^, RunWorkerCompletedEventArgs^ e)
    {
        if (closing) { TryFinishClose(); return; }
        ScanFinished();
        next_scan_btn->Text = CONSTANT::NEXT_SCAN;
        if (e->Cancelled)
        {
            // A partial next scan must not leave sections at different scan generations.
            processManager->MappedSectionList->ClearResultList();
            ClearResults();
        }
        FinishWork(e);
        if (e->Cancelled) next_scan_btn->Enabled = false;
    }

    void MainForm::update_result_list_worker_RunWorkerCompleted(Object^, RunWorkerCompletedEventArgs^ e)
    {
        if (closing) { TryFinishClose(); return; }
        refresh_btn->Text = CONSTANT::REFRESH;
        FinishWork(e);
    }

    void MainForm::dump_dialog(int sectionID)
    {
        if (sectionID < 0) return;
        MappedSection^ section = processManager->MappedSectionList[sectionID];

        save_file_dialog->Filter = "Binary files (*.bin)|*.bin|All files (*.*)|*.*";
        save_file_dialog->FilterIndex = 1;
        save_file_dialog->RestoreDirectory = true;
        save_file_dialog->FileName = processManager->MappedSectionList->GetSectionName(sectionID);

        if (save_file_dialog->ShowDialog() == System::Windows::Forms::DialogResult::OK)
        {
            try { File::WriteAllBytes(save_file_dialog->FileName, memoryHelper->ReadMemory(section->Start, section->Length)); }
            catch (Exception^ e) { ShowError(e); }
        }
    }

    void MainForm::OpenHexEditor(UInt64 address)
    {
        if (!connectedToPS4) return;
        int id = processManager->MappedSectionList->GetMappedSectionID(address);
        if (id < 0) return;
        try
        {
            MappedSection^ section = processManager->MappedSectionList[id];
            (gcnew HexEditor(memoryHelper, (int)(address - section->Start), section))->Show(this);
        }
        catch (Exception^ e) { ShowError(e); }
    }

    UInt64 MainForm::SelectedResultAddress()
    {
        return ParseHex(ResultRow(result_list_view->SelectedIndices[0])->SubItems[RESULT_LIST_ADDRESS]->Text);
    }

    void MainForm::result_list_view_hex_item_Click(Object^, EventArgs^)
    {
        if (result_list_view->SelectedIndices->Count == 1)
            OpenHexEditor(SelectedResultAddress());
    }

    // A right click picks the region under the mouse, or none on empty space
    void MainForm::section_list_box_MouseDown(Object^, MouseEventArgs^ e)
    {
        if (e->Button != System::Windows::Forms::MouseButtons::Right) return;
        int row = section_list_box->IndexFromPoint(e->Location);
        if (row >= 0 && row < section_list_box->Items->Count && section_list_box->GetItemRectangle(row).Contains(e->Location))
            section_list_box->SelectedIndex = row;
        else
            section_list_box->ClearSelected();
    }

    void MainForm::section_menu_Opening(Object^ sender, CancelEventArgs^)
    {
        EnableItems(sender, section_list_box->SelectedIndex >= 0);
    }

    void MainForm::sectionView_Click(Object^, EventArgs^)
    {
        int row = section_list_box->SelectedIndex;
        int id = row >= 0 && row < visibleSections->Count ? visibleSections[row] : -1;
        if (id < 0 || id >= processManager->MappedSectionList->Count) return;
        try
        {
            (gcnew HexEditor(memoryHelper, 0, processManager->MappedSectionList[id]))->Show(this);
        }
        catch (Exception^ e) { ShowError(e); }
    }

    void MainForm::sectionDump_Click(Object^, EventArgs^) { dump_dialog(section_list_box->SelectedIndex >= 0 ? visibleSections[section_list_box->SelectedIndex] : -1); }

    void MainForm::section_list_box_ItemCheck(Object^, ItemCheckEventArgs^ e)
    {
        if (updatingList) return;
        processManager->MappedSectionList->SectionCheck(visibleSections[e->Index], e->NewValue == CheckState::Checked);
        UpdateCounts();
    }

    void MainForm::AddCheatRow(Cheat^ cheat)
    {
        int index = cheat_list_view->Rows->Add();
        DataGridViewCellCollection^ cells = cheat_list_view->Rows[index]->Cells;
        CheatOperator^ destination = cheat->GetDestination();
        CheatOperator^ source = cheat->GetSource();

        cells[CHEAT_LIST_ADDRESS]->Value = destination->Display();
        cells[CHEAT_LIST_TYPE]->Value = MemoryHelper::GetStringOfValueType(source->ValueType);
        cells[CHEAT_LIST_VALUE]->Value = source->Display();
        cells[CHEAT_LIST_SECTION]->Value =
            processManager->MappedSectionList->GetSectionName(destination->GetSectionID());
        cells[CHEAT_LIST_LOCK]->Value = cheat->Lock;
        cells[CHEAT_LIST_DESC]->Value = cheat->Description;
    }

    void MainForm::new_data_cheat(UInt64 address, String^ type, String^ data, bool locked, String^ description)
    {
        try
        {
            if (processManager->MappedSectionList->GetMappedSectionID(address) == -1)
            {
                MessageBox::Show("Address is out of range!");
                return;
            }
            ScanValueType valueType = MemoryHelper::GetValueTypeByString(type);
            DataCheat^ cheat = gcnew DataCheat(
                gcnew DataCheatOperator(data, valueType, processManager),
                gcnew AddressCheatOperator(address, processManager),
                locked, description, processManager);
            AddCheatRow(cheat);
            cheatList->Add(cheat);
        }
        catch (Exception^ e) { ShowError(e); }
    }

    void MainForm::new_pointer_cheat(UInt64 address, List<long long>^ offsets, String^ type,
        String^ data, bool locked, String^ description)
    {
        try
        {
            if (processManager->MappedSectionList->GetMappedSectionID(address) == -1)
            {
                MessageBox::Show("Address is out of range!");
                return;
            }
            ScanValueType valueType = MemoryHelper::GetValueTypeByString(type);
            List<OffsetCheatOperator^>^ operators = gcnew List<OffsetCheatOperator^>();
            for each (long long offset in offsets)
                operators->Add(gcnew OffsetCheatOperator(offset, ScanValueType::ULONG_TYPE, processManager));

            DataCheatOperator^ source = gcnew DataCheatOperator(data, valueType, processManager);
            SimplePointerCheatOperator^ destination = gcnew SimplePointerCheatOperator(
                gcnew AddressCheatOperator(address, processManager), operators, valueType, processManager);
            if (valueType == ScanValueType::HEX_TYPE || valueType == ScanValueType::STRING_TYPE)
                destination->SetDataLength(source->Get()->Length);
            SimplePointerCheat^ cheat = gcnew SimplePointerCheat(
                source, destination, locked, description, processManager);
            AddCheatRow(cheat);
            cheatList->Add(cheat);
        }
        catch (Exception^ e) { ShowError(e); }
    }

    void MainForm::AddToCheatList(ListViewItem^ item)
    {
        new_data_cheat(ParseHex(item->SubItems[RESULT_LIST_ADDRESS]->Text),
            item->SubItems[RESULT_LIST_TYPE]->Text, item->SubItems[RESULT_LIST_VALUE]->Text, false, "");
    }

    void MainForm::result_list_view_DoubleClick(Object^, EventArgs^)
    {
        if (result_list_view->SelectedIndices->Count == 1)
            AddToCheatList(ResultRow(result_list_view->SelectedIndices[0]));
    }

    void MainForm::result_list_view_add_to_cheat_list_Click(Object^, EventArgs^)
    {
        int selected = result_list_view->SelectedIndices->Count;
        if (selected > MAX_ADD)
        {
            MessageBox::Show("Select " + MAX_ADD.ToString() + " results or fewer to add at once.");
            return;
        }
        for (int i = 0; i < selected; ++i)
            AddToCheatList(ResultRow(result_list_view->SelectedIndices[i]));
    }

    // Writes the value shown in the grid to the console
    void MainForm::WriteCheat(int row)
    {
        if (!connectedToPS4) throw gcnew InvalidOperationException("Not connected to the PS4.");
        if (row < 0 || row >= cheatList->Count || row >= cheat_list_view->Rows->Count)
            throw gcnew ArgumentOutOfRangeException("row");
        DataCheatOperator^ source = safe_cast<DataCheatOperator^>(cheatList[row]->GetSource());
        source->Set(safe_cast<String^>(cheat_list_view->Rows[row]->Cells[CHEAT_LIST_VALUE]->Value));
        cheatList[row]->GetDestination()->SetRuntime(source);
    }

    void MainForm::edit_cheat_value_Click(Object^, EventArgs^)
    {
        if (GetSelectedCheatRows()->Count == 0)
        {
            MessageBox::Show("Select one or more cheats first.");
            return;
        }

        Form^ dialog = gcnew Form();
        dialog->Text = "Edit Selected Cheat Values";
        dialog->FormBorderStyle = System::Windows::Forms::FormBorderStyle::FixedDialog;
        dialog->StartPosition = FormStartPosition::CenterParent;
        dialog->MinimizeBox = false;
        dialog->MaximizeBox = false;
        dialog->ShowInTaskbar = false;
        dialog->ClientSize = System::Drawing::Size(360, 105);

        Label^ prompt = gcnew Label();
        prompt->Text = "New value for all selected cheats:";
        prompt->AutoSize = true;
        prompt->Location = System::Drawing::Point(10, 12);
        dialog->Controls->Add(prompt);

        TextBox^ editor = gcnew TextBox();
        editor->Location = System::Drawing::Point(10, 35);
        editor->Size = System::Drawing::Size(340, 22);
        if (GetSelectedCheatRows()->Count == 1)
            editor->Text = safe_cast<String^>(GetSelectedCheatRows()[0]->Cells[CHEAT_LIST_VALUE]->Value);
        dialog->Controls->Add(editor);

        Button^ apply = gcnew Button();
        apply->Text = "Apply";
        apply->DialogResult = System::Windows::Forms::DialogResult::OK;
        apply->Location = System::Drawing::Point(194, 70);
        dialog->Controls->Add(apply);
        Button^ cancel = gcnew Button();
        cancel->Text = "Cancel";
        cancel->DialogResult = System::Windows::Forms::DialogResult::Cancel;
        cancel->Location = System::Drawing::Point(275, 70);
        dialog->Controls->Add(cancel);
        dialog->AcceptButton = apply;
        dialog->CancelButton = cancel;
        Theme::Apply(dialog);

        if (dialog->ShowDialog(this) != System::Windows::Forms::DialogResult::OK) return;

        List<int>^ indexes = gcnew List<int>();
        for each (DataGridViewRow ^ row in GetSelectedCheatRows())
            if (row->Index >= 0 && row->Index < cheatList->Count) indexes->Add(row->Index);
        indexes->Sort();

        // Parse every value before writing anything, so a type/format mismatch
        // cannot leave only part of the selection changed.
        List<DataCheatOperator^>^ parsed = gcnew List<DataCheatOperator^>();
        try
        {
            for each (int index in indexes)
            {
                DataCheatOperator^ current = safe_cast<DataCheatOperator^>(cheatList[index]->GetSource());
                parsed->Add(gcnew DataCheatOperator(editor->Text, current->ValueType, processManager));
            }
            for (int i = 0; i < indexes->Count; ++i)
            {
                int index = indexes[i];
                DataCheatOperator^ source = safe_cast<DataCheatOperator^>(cheatList[index]->GetSource());
                source->Set(parsed[i]);
                cheatList[index]->GetDestination()->SetRuntime(source);
                DataGridViewCell^ valueCell = cheat_list_view->Rows[index]->Cells[CHEAT_LIST_VALUE];
                valueCell->Value = source->Display();
                FlashCheatCell(valueCell);
            }
        }
        catch (Exception^ ex) { ShowError(ex); }
    }

    void MainForm::cheat_list_view_CellEndEdit(Object^, DataGridViewCellEventArgs^ e)
    {
        if (e->RowIndex < 0 || e->RowIndex >= cheatList->Count) return;
        try
        {
            if (e->ColumnIndex == CHEAT_LIST_VALUE)
            {
                DataGridViewCell^ cell = cheat_list_view->Rows[e->RowIndex]->Cells[CHEAT_LIST_VALUE];
                try { WriteCheat(e->RowIndex); }
                finally { cell->Value = cheatList[e->RowIndex]->GetSource()->Display(); }
            }
            else if (e->ColumnIndex == CHEAT_LIST_DESC)
                cheatList[e->RowIndex]->Description =
                safe_cast<String^>(cheat_list_view->Rows[e->RowIndex]->Cells[CHEAT_LIST_DESC]->Value);
        }
        catch (Exception^ ex) { ShowError(ex); }
    }

    void MainForm::cheat_list_view_CellClick(Object^, DataGridViewCellEventArgs^ e)
    {
        if (e->RowIndex < 0 || e->ColumnIndex < 0) return;

        if (e->ColumnIndex == CHEAT_LIST_LOCK)
        {
            cheat_list_view->EndEdit();
            cheatList[e->RowIndex]->Lock =
                safe_cast<bool>(cheat_list_view->Rows[e->RowIndex]->Cells[CHEAT_LIST_LOCK]->Value);
        }
    }

    void MainForm::cheat_list_view_RowsRemoved(Object^, DataGridViewRowsRemovedEventArgs^ e)
    {
        if (e->RowIndex >= 0 && e->RowIndex < cheatList->Count)
            cheatList->RemoveAt(e->RowIndex);
    }

    void MainForm::add_address_btn_Click(Object^, EventArgs^)
    {
        NewAddress^ dialog = gcnew NewAddress(processManager);
        if (dialog->ShowDialog() != System::Windows::Forms::DialogResult::OK)
            return;

        if (processManager->MappedSectionList->GetMappedSectionID(dialog->Address) < 0)
        {
            MessageBox::Show("Invalid Address!!");
            return;
        }

        if (!dialog->IsPointer)
            new_data_cheat(dialog->Address, dialog->ValueTypeStr, dialog->Value, dialog->Lock, dialog->Descriptioin);
        else
            new_pointer_cheat(dialog->Address, dialog->OffsetList, dialog->ValueTypeStr, dialog->Value,
                dialog->Lock, dialog->Descriptioin);
    }

    void MainForm::save_address_btn_Click(Object^, EventArgs^)
    {
        save_file_dialog->Filter = "Cheat files (*.cht)|*.cht";
        save_file_dialog->FilterIndex = 1;
        save_file_dialog->RestoreDirectory = true;
        if (save_file_dialog->ShowDialog() == System::Windows::Forms::DialogResult::OK)
            cheatList->SaveFile(save_file_dialog->FileName,
                safe_cast<String^>(processes_comboBox->SelectedItem), processManager);
    }

    void MainForm::load_address_btn_Click(Object^, EventArgs^)
    {
        open_file_dialog->Filter = "Cheat files (*.cht)|*.cht";
        open_file_dialog->FilterIndex = 1;
        open_file_dialog->RestoreDirectory = true;
        if (open_file_dialog->ShowDialog() != System::Windows::Forms::DialogResult::OK)
            return;

        cheat_list_view->Rows->Clear();
        cheatList->Clear();   // Rows->Clear() alone left old entries behind
        try
        {
            cheatList->LoadFile(open_file_dialog->FileName, processManager, processes_comboBox);
            for (int i = 0; i < cheatList->Count; ++i)
                AddCheatRow(cheatList[i]);
        }
        catch (Exception^ ex) { ShowError(ex); }
    }

    // Returns false if reading from the PS4 failed. Locked rows are skipped when "quiet",
    // so the lock timer and this refresh never fight over the same value.
    bool MainForm::RefreshCheatValues()
    {
        try
        {
            for (int i = 0; i < cheatList->Count; ++i)
            {
                // A locked row is owned by the lock timer: live refresh must not
                // read it back or replace the value displayed in the cheat list.
                bool rowLocked = safe_cast<bool>(cheat_list_view->Rows[i]->Cells[CHEAT_LIST_LOCK]->Value);
                if (rowLocked) cheatList[i]->Lock = true;
                if (cheatList[i]->Lock || rowLocked) continue;
                DataCheatOperator^ source = safe_cast<DataCheatOperator^>(cheatList[i]->GetSource());
                source->Set(cheatList[i]->GetDestination()->GetRuntime());
                cheat_list_view->Rows[i]->Cells[CHEAT_LIST_VALUE]->Value = source->Display();
            }
            return true;
        }
        catch (Exception^) { return false; }
    }

    void MainForm::refresh_cheat_list_Click(Object^, EventArgs^)
    {
        if (!RefreshCheatValues())
            MessageBox::Show("Could not read the cheat values from the PS4.");
    }

    void MainForm::live_cheats_Tick(Object^, EventArgs^)
    {
        if (closing || !live_cheats_box->Checked || cheatList->Count == 0) return;
        if (cheat_list_view->IsCurrentCellInEditMode) return;
        if (new_scan_worker->IsBusy || next_scan_worker->IsBusy || update_result_list_worker->IsBusy) return;
        if (!RefreshCheatValues())
        {
            live_cheats_box->Checked = false;
            msg->ForeColor = Color::Firebrick;
            msg->Text = "Live Cheats turned off: could not read from the PS4.";
        }
    }

    void MainForm::refresh_lock_Tick(Object^, EventArgs^)
    {
        if (closing || !connectedToPS4 || cheatList->Count == 0 || new_scan_worker->IsBusy ||
            next_scan_worker->IsBusy || update_result_list_worker->IsBusy) return;
        try
        {
            for (int i = 0; i < cheatList->Count; ++i)
                if (cheatList[i]->Lock)
                    cheatList[i]->GetDestination()->SetRuntime(cheatList[i]->GetSource());
        }
        catch (Exception^ e)
        {
            for (int i = 0; i < cheatList->Count; ++i)
                cheatList[i]->Lock = false;
            for each (DataGridViewRow ^ row in cheat_list_view->Rows)
                row->Cells[CHEAT_LIST_LOCK]->Value = false;
            msg->ForeColor = Color::Firebrick;
            msg->Text = "Cheat locks stopped: " + e->Message;
        }
    }

    void MainForm::cheat_list_item_delete_Click(Object^, EventArgs^)
    {
        // Remove from the end so row indexes remain stable while deleting.
        List<int>^ indexes = gcnew List<int>();
        for each (DataGridViewRow ^ row in GetSelectedCheatRows())
            if (row->Index >= 0 && row->Index < cheatList->Count)
                indexes->Add(row->Index);
        indexes->Sort();
        for (int i = indexes->Count - 1; i >= 0; --i)
        {
            // RowsRemoved is the single place that synchronizes the model list.
            // Removing from cheatList here as well would delete two cheats per row.
            cheat_list_view->Rows->RemoveAt(indexes[i]);
        }
    }

    void MainForm::SetLock(bool locked)
    {
        for each (DataGridViewRow ^ row in GetSelectedCheatRows())
        {
            if (row->Index >= 0 && row->Index < cheatList->Count)
            {
                cheatList[row->Index]->Lock = locked;
                row->Cells[CHEAT_LIST_LOCK]->Value = locked;
            }
        }
    }

    void MainForm::cheat_list_item_lock_Click(Object^, EventArgs^) { SetLock(true); }
    void MainForm::cheat_list_time_unlock_Click(Object^, EventArgs^) { SetLock(false); }

    void MainForm::cheat_list_item_hex_view_Click(Object^, EventArgs^)
    {
        if (GetSelectedCheatRows()->Count == 1)
            OpenHexEditor(ParseHex(GetSelectedCheatRows()[0]->Cells[CHEAT_LIST_ADDRESS]->Value));
    }

    List<DataGridViewRow^>^ MainForm::GetSelectedCheatRows()
    {
        List<DataGridViewRow^>^ rows = gcnew List<DataGridViewRow^>();
        for each (DataGridViewCell ^ cell in cheat_list_view->SelectedCells)
        {
            DataGridViewRow^ row = cell->OwningRow;
            if (row != nullptr && row->Index >= 0 && !rows->Contains(row)) rows->Add(row);
        }
        for each (DataGridViewRow ^ row in cheat_list_view->SelectedRows)
            if (row != nullptr && row->Index >= 0 && !rows->Contains(row)) rows->Add(row);
        return rows;
    }

    void MainForm::cheat_list_view_MouseDown(Object^, MouseEventArgs^ e)
    {
        if (e->Button != System::Windows::Forms::MouseButtons::Right)
            return;

        DataGridView::HitTestInfo^ hit = cheat_list_view->HitTest(e->X, e->Y);
        cheat_list_view->EndEdit();
        if (hit->RowIndex < 0 || hit->ColumnIndex < 0)
        {
            // Right-clicking empty space deselects, so the menu cannot act on a row elsewhere
            cheat_list_view->ClearSelection();
            cheat_list_view->CurrentCell = nullptr;
            return;
        }
        DataGridViewCell^ clicked = cheat_list_view->Rows[hit->RowIndex]->Cells[hit->ColumnIndex];
        if (!clicked->Selected)
        {
            cheat_list_view->ClearSelection();
            cheat_list_view->CurrentCell = clicked;
            clicked->Selected = true;
        }
        else
        {
            // Moving the current cell must not drop a multi-selection
            List<DataGridViewCell^>^ selected = gcnew List<DataGridViewCell^>();
            for each (DataGridViewCell ^ cell in cheat_list_view->SelectedCells) selected->Add(cell);
            cheat_list_view->CurrentCell = clicked;
            for each (DataGridViewCell ^ cell in selected) cell->Selected = true;
        }
    }

    bool MainForm::MultipleAddressesSelected()
    {
        int count = 0;
        for each (DataGridViewCell ^ cell in cheat_list_view->SelectedCells)
            if (cell->ColumnIndex == CHEAT_LIST_ADDRESS) ++count;
        return count > 1;
    }

    // Double-clicking an Address, Type, Value or Description cell goes straight to Edit.
    // Ctrl and Shift clicks only build a selection; right-click > Edit then changes all of it.
    void MainForm::cheat_list_view_CellMouseDoubleClick(Object^, DataGridViewCellMouseEventArgs^ e)
    {
        if (e->Button != System::Windows::Forms::MouseButtons::Left || e->RowIndex < 0
            || Control::ModifierKeys != Keys::None)
            return;
        if (e->ColumnIndex == CHEAT_LIST_ADDRESS || e->ColumnIndex == CHEAT_LIST_TYPE
            || e->ColumnIndex == CHEAT_LIST_VALUE || e->ColumnIndex == CHEAT_LIST_DESC)
            // Let the grid finish updating its selection before the dialog opens
            BeginInvoke(gcnew MethodInvoker(this, &MainForm::OpenCheatEditor));
    }

    void MainForm::result_menu_Opening(Object^ sender, CancelEventArgs^)
    {
        EnableItems(sender, result_list_view->SelectedIndices->Count > 0);
        result_hex_item->Enabled = result_list_view->SelectedIndices->Count == 1;
        result_asm_item->Enabled = result_hex_item->Enabled;
    }

    // Edit is greyed out when several addresses are selected,
    // Hex Editor when the selection covers more than one cheat
    void MainForm::cheat_menu_Opening(Object^ sender, CancelEventArgs^)
    {
        int selected = GetSelectedCheatRows()->Count;
        EnableItems(sender, selected > 0);
        cheat_hex_item->Enabled = selected == 1;
        cheat_asm_item->Enabled = cheat_hex_item->Enabled;
        cheat_find_item->Enabled = cheat_hex_item->Enabled;
        cheat_edit_item->Enabled = selected > 0 && !(cheat_list_view->CurrentCell != nullptr
            && cheat_list_view->CurrentCell->ColumnIndex == CHEAT_LIST_ADDRESS
            && MultipleAddressesSelected());
    }

    void MainForm::OpenCheatEditor() { cheat_list_item_edit_Click(nullptr, EventArgs::Empty); }

    void MainForm::cheat_list_item_edit_Click(Object^, EventArgs^)
    {
        if (cheat_list_view->CurrentCell == nullptr) return;
        int column = cheat_list_view->CurrentCell->ColumnIndex;

        if (column != CHEAT_LIST_ADDRESS && column != CHEAT_LIST_TYPE &&
            column != CHEAT_LIST_VALUE && column != CHEAT_LIST_DESC)
        {
            MessageBox::Show("Right-click an Address, Type, Value, or Description cell to edit it.",
                "Edit properties", MessageBoxButtons::OK, MessageBoxIcon::Information);
            return;
        }

        List<int>^ indexes = gcnew List<int>();
        for each (DataGridViewCell ^ cell in cheat_list_view->SelectedCells)
        {
            if (cell->ColumnIndex == column && cell->OwningRow != nullptr &&
                cell->OwningRow->Index >= 0 && cell->OwningRow->Index < cheatList->Count &&
                !indexes->Contains(cell->OwningRow->Index))
                indexes->Add(cell->OwningRow->Index);
        }
        if (indexes->Count == 0 && cheat_list_view->CurrentCell->RowIndex >= 0)
            indexes->Add(cheat_list_view->CurrentCell->RowIndex);
        indexes->Sort();
        if (indexes->Count == 0) return;
        if (column == CHEAT_LIST_ADDRESS && indexes->Count > 1) return;

        Cheat^ firstCheat = cheatList[indexes[0]];
        AddressCheatOperator^ firstAddress = dynamic_cast<AddressCheatOperator^>(firstCheat->GetDestination());
        DataCheatOperator^ firstSource = dynamic_cast<DataCheatOperator^>(firstCheat->GetSource());
        if (column == CHEAT_LIST_ADDRESS && firstAddress == nullptr)
        {
            MessageBox::Show("The selected cheat does not have an editable address.",
                "Edit properties", MessageBoxButtons::OK, MessageBoxIcon::Information);
            return;
        }
        if ((column == CHEAT_LIST_TYPE || column == CHEAT_LIST_VALUE) && firstSource == nullptr)
        {
            MessageBox::Show("Type and value editing is supported for data cheats.",
                "Edit properties", MessageBoxButtons::OK, MessageBoxIcon::Information);
            return;
        }

        Form^ dialog = gcnew Form();
        dialog->Text = "Edit properties";
        dialog->FormBorderStyle = System::Windows::Forms::FormBorderStyle::FixedDialog;
        dialog->StartPosition = FormStartPosition::CenterParent;
        dialog->MinimizeBox = false;
        dialog->MaximizeBox = false;
        dialog->ShowInTaskbar = false;
        dialog->ClientSize = System::Drawing::Size(350, 85);

        Label^ prompt = gcnew Label();
        prompt->Text = "Change to:";
        prompt->AutoSize = true;
        prompt->Location = System::Drawing::Point(12, 16);
        dialog->Controls->Add(prompt);

        TextBox^ entry = gcnew TextBox();
        entry->Location = System::Drawing::Point(95, 12);
        entry->Width = 240;

        ComboBox^ types = nullptr;
        if (column == CHEAT_LIST_ADDRESS)
        {
            entry->Text = NumberText::Address(firstAddress->Address);
            dialog->Controls->Add(entry);
        }
        else if (column == CHEAT_LIST_TYPE)
        {
            types = gcnew ComboBox();
            // Keep the type selector on the same baseline as the text editor.
            types->Location = System::Drawing::Point(95, 12);
            types->Width = 240;
            types->DropDownStyle = ComboBoxStyle::DropDownList;
            types->Items->AddRange(CONSTANT::SEARCH_VALUE_TYPE);
            types->SelectedItem = MemoryHelper::GetStringOfValueType(firstSource->ValueType);
            dialog->Controls->Add(types);
        }
        else
        {
            entry->Text = column == CHEAT_LIST_VALUE
                ? firstSource->Display()
                : safe_cast<String^>(cheat_list_view->Rows[indexes[0]]->Cells[CHEAT_LIST_DESC]->Value);
            dialog->Controls->Add(entry);
        }

        Button^ ok = gcnew Button();
        ok->Text = "OK";
        ok->Location = System::Drawing::Point(175, dialog->ClientSize.Height - 34);
        ok->DialogResult = System::Windows::Forms::DialogResult::OK;
        Button^ cancel = gcnew Button();
        cancel->Text = "Cancel";
        cancel->Location = System::Drawing::Point(256, dialog->ClientSize.Height - 34);
        cancel->DialogResult = System::Windows::Forms::DialogResult::Cancel;
        dialog->Controls->Add(ok);
        dialog->Controls->Add(cancel);
        dialog->AcceptButton = ok;
        dialog->CancelButton = cancel;
        Theme::Apply(dialog);
        if (dialog->ShowDialog(this) != System::Windows::Forms::DialogResult::OK) return;

        try
        {
            List<UInt64>^ addresses = gcnew List<UInt64>();
            List<DataCheatOperator^>^ replacements = gcnew List<DataCheatOperator^>();
            ScanValueType selectedType = ScanValueType::NONE_TYPE;

            if (column == CHEAT_LIST_TYPE)
            {
                if (types->SelectedItem == nullptr)
                    throw gcnew ArgumentException("Select a data type.");
                selectedType = MemoryHelper::GetValueTypeByString(safe_cast<String^>(types->SelectedItem));
            }

            // Validate/build all replacements before mutating the cheat list.
            for each (int index in indexes)
            {
                Cheat^ cheat = cheatList[index];
                AddressCheatOperator^ address = dynamic_cast<AddressCheatOperator^>(cheat->GetDestination());
                DataCheatOperator^ source = dynamic_cast<DataCheatOperator^>(cheat->GetSource());

                if (column == CHEAT_LIST_ADDRESS)
                {
                    if (address == nullptr)
                        throw gcnew ArgumentException("All selected cheats must have editable addresses.");
                    UInt64 newAddress = NumberText::ParseAddress(entry->Text);
                    if (processManager->MappedSectionList->GetMappedSectionID(newAddress) < 0)
                        throw gcnew ArgumentException("Address is outside the selected process maps.");
                    addresses->Add(newAddress);
                }
                else if (column == CHEAT_LIST_TYPE)
                {
                    if (source == nullptr)
                        throw gcnew ArgumentException("All selected cheats must be data cheats.");
                    // Reinterpret the existing bytes using the newly selected type.
                    // Numeric types can have different widths, so resize the byte buffer
                    // to the selected type before constructing the replacement.
                    array<Byte>^ raw = source->Get();
                    int targetLength = raw->Length;
                    if (selectedType != ScanValueType::HEX_TYPE &&
                        selectedType != ScanValueType::STRING_TYPE)
                    {
                        MemoryHelper^ typeHelper = gcnew MemoryHelper(true, 0);
                        typeHelper->InitMemoryHandler(selectedType, CompareType::NONE, false);
                        targetLength = typeHelper->Length;
                    }
                    array<Byte>^ typedBytes = gcnew array<Byte>(targetLength);
                    if (raw->Length > 0 && targetLength > 0)
                        Buffer::BlockCopy(raw, 0, typedBytes, 0, Math::Min(raw->Length, targetLength));
                    replacements->Add(gcnew DataCheatOperator(typedBytes, selectedType, processManager));
                }
                else if (column == CHEAT_LIST_VALUE)
                {
                    if (source == nullptr)
                        throw gcnew ArgumentException("All selected cheats must be data cheats.");
                    // A value edit retains each cheat's existing type; no type editor is shown.
                    replacements->Add(gcnew DataCheatOperator(entry->Text, source->ValueType, processManager));
                }
            }

            for (int i = 0; i < indexes->Count; ++i)
            {
                int index = indexes[i];
                Cheat^ cheat = cheatList[index];
                DataGridViewRow^ row = cheat_list_view->Rows[index];

                if (column == CHEAT_LIST_DESC)
                {
                    cheat->Description = entry->Text;
                    row->Cells[CHEAT_LIST_DESC]->Value = cheat->Description;
                    FlashCheatCell(row->Cells[CHEAT_LIST_DESC]);
                }
                else if (column == CHEAT_LIST_ADDRESS)
                {
                    AddressCheatOperator^ address = safe_cast<AddressCheatOperator^>(cheat->GetDestination());
                    address->Address = addresses[i];
                    int section = processManager->MappedSectionList->GetMappedSectionID(addresses[i]);
                    row->Cells[CHEAT_LIST_ADDRESS]->Value = address->Display();
                    row->Cells[CHEAT_LIST_SECTION]->Value =
                        processManager->MappedSectionList->GetSectionName(section);
                    // Refresh the displayed value from the newly selected address.
                    DataCheatOperator^ source = dynamic_cast<DataCheatOperator^>(cheat->GetSource());
                    if (source != nullptr && connectedToPS4)
                    {
                        source->Set(address->GetRuntime());
                        row->Cells[CHEAT_LIST_VALUE]->Value = source->Display();
                        FlashCheatCell(row->Cells[CHEAT_LIST_VALUE]);
                    }
                    FlashCheatCell(row->Cells[CHEAT_LIST_ADDRESS]);
                    FlashCheatCell(row->Cells[CHEAT_LIST_SECTION]);
                }
                else
                {
                    DataCheatOperator^ replacement = replacements[i];
                    cheat->SetSource(replacement);
                    cheat->GetDestination()->ValueType = replacement->ValueType;
                    cheat->GetDestination()->SetDataLength(replacement->Get()->Length);
                    row->Cells[CHEAT_LIST_TYPE]->Value =
                        MemoryHelper::GetStringOfValueType(replacement->ValueType);
                    row->Cells[CHEAT_LIST_VALUE]->Value = replacement->Display();
                    // Only the value cell flashes; the type label remains black.
                    FlashCheatCell(row->Cells[CHEAT_LIST_VALUE]);
                    // A new value is written to the console, as "Edit Value" does
                    if (column == CHEAT_LIST_VALUE && connectedToPS4)
                        cheat->GetDestination()->SetRuntime(replacement);
                }
            }
        }
        catch (Exception^ ex) { ShowError(ex); }
    }

    void MainForm::cheat_list_item_find_pointer_Click(Object^, EventArgs^)
    {
        if (!connectedToPS4 || GetSelectedCheatRows()->Count != 1) return;
        DataGridViewRow^ row = GetSelectedCheatRows()[0];
        try
        {
            UInt64 address = ParseHex(row->Cells[CHEAT_LIST_ADDRESS]->Value);
            String^ type = safe_cast<String^>(row->Cells[CHEAT_LIST_TYPE]->Value);
            (gcnew PointerFinder(this, address, type, processManager))->Show();
        }
        catch (Exception^) {}
    }

    void MainForm::processes_comboBox_SelectedIndexChanged(Object^, EventArgs^)
    {
        if (updatingProcessList) return;

        if (!connectedToPS4 || processes_comboBox->SelectedIndex < 0)
        {
            bool hadProcess = Util::DefaultProcessID != 0;
            Util::DefaultProcessID = 0;
            if (connectedToPS4 && hadProcess)
            {
                live_cheats_box->Checked = false;
                cheatList->Clear();
                cheat_list_view->Rows->Clear();
                ClearResults();
                processManager->MappedSectionList->Clear();
                section_list_box->Items->Clear();
                visibleSections->Clear();
                UpdateCounts();
            }
            return;
        }

        try
        {
            Nullable<ProcessInfo> info = processManager->GetProcessInfo(processes_comboBox->Text);
            if (!info.HasValue)
            {
                Util::DefaultProcessID = 0;
                live_cheats_box->Checked = false;
                cheatList->Clear();
                cheat_list_view->Rows->Clear();
                ClearResults();
                processManager->MappedSectionList->Clear();
                section_list_box->Items->Clear();
                visibleSections->Clear();
                UpdateCounts();
                msg->Text = "No process information found.";
                return;
            }

            // A cheat uses the selected PID dynamically; never apply one game's
            // absolute addresses to a different process.
            if (Util::DefaultProcessID != 0 && Util::DefaultProcessID != info.Value.pid)
            {
                live_cheats_box->Checked = false;
                cheatList->Clear();
                cheat_list_view->Rows->Clear();
            }
            Util::DefaultProcessID = info.Value.pid;

            ClearResults();
            processManager->MappedSectionList->Clear();
            section_list_box->Items->Clear();
            visibleSections->Clear();
            ProcessMap^ map = MemoryHelper::GetProcessMaps(info.Value.pid);
            if (map == nullptr)
            {
                Util::DefaultProcessID = 0;
                live_cheats_box->Checked = false;
                cheatList->Clear();
                cheat_list_view->Rows->Clear();
                msg->Text = "No process maps found.";
                UpdateCounts();
                return;
            }
            processManager->MappedSectionList->InitMemorySectionList(map);
            RebuildSectionList();
        }
        catch (Exception^ e) { MessageBox::Show(e->Message); }
    }

    // Returns false if the PS4 did not answer
    bool MainForm::LoadProcessList()
    {
        ProcessList^ list = MemoryHelper::GetProcessList();
        if (list == nullptr || list->processes == nullptr || !MemoryHelper::IsConnected())
        {
            SetConnected(false);
            return false;
        }

        SetConnected(true);
        updatingProcessList = true;
        processes_comboBox->BeginUpdate();
        try
        {
            processes_comboBox->Items->Clear();
            int defaultIndex = 0;
            bool foundDefault = false;

            for each (libdebug::Process ^ process in list->processes)
            {
                if (process == nullptr || String::IsNullOrWhiteSpace(process->name)) continue;
                int idx = processes_comboBox->Items->Add(process->name);
                if (!foundDefault && process->name == "eboot.bin")
                {
                    defaultIndex = idx;
                    foundDefault = true;
                }
            }

            processes_comboBox->SelectedIndex = processes_comboBox->Items->Count > 0 ? defaultIndex : -1;
        }
        finally
        {
            processes_comboBox->EndUpdate();
            updatingProcessList = false;
        }

        processes_comboBox_SelectedIndexChanged(nullptr, EventArgs::Empty);
        return true;
    }

    void MainForm::connect_btn_Click(Object^, EventArgs^)
    {
        connect_btn->Enabled = false;
        status_label->ForeColor = Color::DarkOrange;
        status_label->Text = "Connecting...";
        status_label->Refresh();
        try
        {
            MemoryHelper::Disconnect();
            SetConnected(false); // discard cheats/maps tied to the previous session
            // Probe the debug port first, so a wrong IP fails after a few seconds.
            bool connected = WaitForDebugServer(ip_box->Text, DEBUG_SERVER_PORT, 3000)
                && MemoryHelper::Connect(ip_box->Text) && LoadProcessList();
            if (!connected) MemoryHelper::Disconnect();
            else Util::ConsoleIP = ip_box->Text->Trim();
            SetConnected(connected);
            msg->ForeColor = connected ? Color::Green : Color::Firebrick;
            msg->Text = connected ? "Connected to PS4." : "Could not connect to the PS4.";
            if (!connected)
                MessageBox::Show(this, "Could not connect to the PS4 at \"" + ip_box->Text
                    + "\".\n\nCheck the IP address and make sure the payload has been sent.",
                    "Connection failed", MessageBoxButtons::OK, MessageBoxIcon::Warning);
        }
        catch (Exception^ e)
        {
            SetConnected(false);
            ShowError(e);
        }
        finally { connect_btn->Enabled = true; }
    }

    void MainForm::disconnect_btn_Click(Object^, EventArgs^)
    {
        if (!connectedToPS4) return;
        disconnect_btn->Enabled = false;
        try
        {
            bool disconnected = MemoryHelper::Disconnect();
            SetConnected(false);
            msg->ForeColor = disconnected ? Color::Black : Color::DarkOrange;
            msg->Text = disconnected
                ? "Disconnected from PS4."
                : "Disconnected locally; one or more remote sockets did not close cleanly.";
        }
        catch (Exception^ e)
        {
            SetConnected(false);
            msg->ForeColor = Color::DarkOrange;
            msg->Text = "Disconnected with a warning: " + e->Message;
        }
    }

    void MainForm::get_processes_btn_Click(Object^, EventArgs^)
    {
        try
        {
            if (!LoadProcessList())
            {
                msg->ForeColor = Color::Firebrick;
                msg->Text = "Not connected. Click Connect to PS4 first.";
            }
        }
        catch (Exception^ e) { ShowError(e); }
    }

    // Avoid flooding the UI message queue: progress is refreshed at most once
    // per second, while the final completion report is always sent separately.
    void MainForm::ReportProgressIfDue(BackgroundWorker^ worker, int percent)
    {
        if (worker == nullptr || !worker->WorkerReportsProgress) return;
        long long now = System::Diagnostics::Stopwatch::GetTimestamp();
        long long previous = Interlocked::Read(progressLastReportTicks);
        if (now - previous < System::Diagnostics::Stopwatch::Frequency) return;
        if (Interlocked::CompareExchange(progressLastReportTicks, now, previous) == previous)
            worker->ReportProgress(percent);
    }

    void MainForm::SetProgress(int percent)
    {
        percent = Math::Max(0, Math::Min(100, percent));
        progressBar->Value = percent;
        percent_label->Text = percent.ToString() + "%";
    }

    void MainForm::ScanStarted()
    {
        scanClock->Restart();
        scan_time_label->Text = "Scan time: running...";
        pausedByScan = false;
        if (auto_pause_box->Checked && processes_comboBox->SelectedIndex >= 0)
        {
            try { MemoryHelper::Pause(Util::DefaultProcessID); pausedByScan = true; }
            catch (Exception^ e)
            {
                msg->ForeColor = Color::Firebrick;
                msg->Text = "Auto pause failed: " + e->Message;
            }
        }
    }

    void MainForm::ScanFinished()
    {
        scanClock->Stop();
        scan_time_label->Text = String::Format("Scan time: {0:F2} s", scanClock->Elapsed.TotalSeconds);
        if (pausedByScan)
        {
            pausedByScan = false;
            try { MemoryHelper::Resume(Util::DefaultProcessID); }
            catch (Exception^ e) { MessageBox::Show("Could not resume the game: " + e->Message); }
        }
    }

    void MainForm::disassembler_btn_Click(Object^, EventArgs^) { OpenDisassembler(0); }

    void MainForm::result_list_view_disassemble_Click(Object^, EventArgs^)
    {
        if (result_list_view->SelectedIndices->Count == 1)
            OpenDisassembler(SelectedResultAddress());
    }

    void MainForm::cheat_list_item_disassemble_Click(Object^, EventArgs^)
    {
        if (GetSelectedCheatRows()->Count != 1) return;
        try { OpenDisassembler(ParseHex(GetSelectedCheatRows()[0]->Cells[CHEAT_LIST_ADDRESS]->Value)); }
        catch (Exception^ e) { ShowError(e); }
    }

    void MainForm::OpenDisassembler(UInt64 address)
    {
        if (!connectedToPS4 || Util::DefaultProcessID == 0)
        {
            msg->ForeColor = Color::Red;
            msg->Text = "Connect and select a process first.";
            return;
        }
        try
        {
            DisassemblerForm^ open = dynamic_cast<DisassemblerForm^>(disassembler);
            if (open != nullptr && !open->IsDisposed)
            {
                if (open->ProcessId == Util::DefaultProcessID)
                {
                    open->Activate();
                    if (address != 0) open->ShowAddress(address);
                    return;
                }
                open->Close();
            }
            DisassemblerForm^ created = gcnew DisassemblerForm(Util::DefaultProcessID);
            created->Killed += gcnew EventHandler(this, &MainForm::disassembler_Killed);
            disassembler = created;
            created->Show(this);
            if (address != 0) created->ShowAddress(address);
        }
        catch (Exception^ e) { ShowError(e); }
    }

    void MainForm::disassembler_Killed(Object^, EventArgs^)
    {
        msg->ForeColor = Color::Black;
        msg->Text = "Process killed.";
        LoadProcessList();
    }

    void MainForm::pause_btn_Click(Object^, EventArgs^)
    {
        try
        {
            MemoryHelper::Pause(Util::DefaultProcessID);
            msg->ForeColor = Color::Black;
            msg->Text = "Process paused.";
        }
        catch (Exception^ e) { ShowError(e); }
    }

    void MainForm::resume_btn_Click(Object^, EventArgs^)
    {
        try
        {
            MemoryHelper::Resume(Util::DefaultProcessID);
            msg->ForeColor = Color::Black;
            msg->Text = "Process resumed.";
        }
        catch (Exception^ e) { ShowError(e); }
    }

    void MainForm::kill_btn_Click(Object^, EventArgs^)
    {
        if (processes_comboBox->SelectedIndex < 0) return;
        if (MessageBox::Show(this, "Close \"" + processes_comboBox->Text + "\" on the PS4? Unsaved progress will be lost.",
            "Kill process", MessageBoxButtons::YesNo, MessageBoxIcon::Warning) != System::Windows::Forms::DialogResult::Yes)
            return;
        try
        {
            MemoryHelper::Kill(Util::DefaultProcessID);
            msg->ForeColor = Color::Black;
            msg->Text = "Process killed.";
            LoadProcessList();
        }
        catch (Exception^ e) { ShowError(e); }
    }

    // Shows the sections that match the filter, or all of them
    void MainForm::RebuildSectionList()
    {
        array<String^>^ words = filter_text->Text->Split(gcnew array<wchar_t>{ L',' }, StringSplitOptions::RemoveEmptyEntries);
        for (int i = 0; i < words->Length; ++i) words[i] = words[i]->Trim();

        updatingList = true;
        section_list_box->BeginUpdate();
        section_list_box->Items->Clear();
        visibleSections->Clear();

        MappedSectionList^ sections = processManager->MappedSectionList;
        for (int i = 0; i < sections->Count; ++i)
        {
            // Memory ruled out by Writable / Executable is also unticked, so it is never scanned
            if (!ProtectionMatches(writable_box, (sections[i]->Prot & 2) != 0)
                || !ProtectionMatches(executable_box, (sections[i]->Prot & 4) != 0))
            {
                sections->SectionCheck(i, false);
                continue;
            }
            if (filter_box->Checked)
            {
                bool match = false;
                for each (String ^ word in words)
                    if (word->Length > 0 && sections[i]->Name->IndexOf(word, StringComparison::OrdinalIgnoreCase) >= 0)
                        match = true;
                if (!match) continue;
            }
            visibleSections->Add(i);
            section_list_box->Items->Add(sections->GetSectionName(i), sections[i]->Check);
        }
        section_list_box->EndUpdate();
        updatingList = false;
        UpdateCounts();
    }

    // Checked: only memory with the flag. Unchecked: only without. Gray: either.
    bool MainForm::ProtectionMatches(CheckBox^ box, bool has)
    {
        return box->CheckState == CheckState::Indeterminate || (box->CheckState == CheckState::Checked) == has;
    }

    void MainForm::UpdateCounts()
    {
        int selected = 0;
        MappedSectionList^ sections = processManager->MappedSectionList;
        for (int i = 0; i < sections->Count; ++i)
            if (sections[i]->Check) ++selected;
        selected_label->Text = selected.ToString();
        total_label->Text = section_list_box->Items->Count.ToString();
    }

    void MainForm::filter_Changed(Object^, EventArgs^)
    {
        RebuildSectionList();
    }

    void MainForm::SetConnected(bool connected)
    {
        bool wasConnected = connectedToPS4;
        connectedToPS4 = connected;
        status_label->Text = connected ? "Connected" : "Disconnected";
        status_label->ForeColor = connected ? Color::Green : Color::Red;
        disconnect_btn->Enabled = connected;
        send_payload_btn->Enabled = true;

        if (!connected && (wasConnected || Util::DefaultProcessID != 0))
        {
            Util::DefaultProcessID = 0;
            live_cheats_box->Checked = false;
            cheatList->Clear();
            cheat_list_view->Rows->Clear();
            ClearResults();
            processManager->MappedSectionList->Clear();
            section_list_box->Items->Clear();
            visibleSections->Clear();
            processes_comboBox->BeginUpdate();
            processes_comboBox->SelectedIndex = -1;
            processes_comboBox->Items->Clear();
            processes_comboBox->EndUpdate();
            UpdateCounts();
        }
        SetButtons(true);
    }

    // While connected, ask the PS4 for its process list now and then to notice a lost connection
    void MainForm::connection_timer_Tick(Object^, EventArgs^)
    {
        if (closing) return;
        bool busy = new_scan_worker->IsBusy || next_scan_worker->IsBusy
            || update_result_list_worker->IsBusy || connection_worker->IsBusy;
        if (!busy && status_label->Text == "Connected")
            connection_worker->RunWorkerAsync();
    }

    void MainForm::connection_worker_DoWork(Object^, DoWorkEventArgs^ e)
    {
        if (connection_worker->CancellationPending) { e->Cancel = true; return; }
        e->Result = MemoryHelper::GetProcessList() != nullptr;
        if (connection_worker->CancellationPending) e->Cancel = true;
    }

    void MainForm::connection_worker_Completed(Object^, RunWorkerCompletedEventArgs^ e)
    {
        if (closing) { TryFinishClose(); return; }
        if (e->Error != nullptr || e->Result == nullptr || !safe_cast<bool>(e->Result))
        {
            MemoryHelper::Disconnect();
            SetConnected(false);
        }
    }

    void MainForm::SendPayload(String^ ip, String^ path, int port)
    {
        Socket socket(AddressFamily::InterNetwork, SocketType::Stream, ProtocolType::Tcp);
        IAsyncResult^ pending = socket.BeginConnect(ip, port, nullptr, nullptr);
        if (!pending->AsyncWaitHandle->WaitOne(5000))
            throw gcnew Exception(String::Format(
                "No answer from {0} on port {1}.\n\nCheck the IP address, and that the payload loader "
                "on the PS4 is turned on and using this port.", ip, port));
        socket.EndConnect(pending);
        socket.SendFile(path);
        socket.Shutdown(SocketShutdown::Send);
    }

    String^ MainForm::FindNgPayload()
    {
        String^ dir = Path::Combine(Application::StartupPath, "payloads");
        if (Directory::Exists(dir))
        {
            array<String^>^ files = Directory::GetFiles(dir, "ps4debug-ng*.bin", SearchOption::AllDirectories);
            if (files->Length > 0)
            {
                Array::Sort(files, StringComparer::OrdinalIgnoreCase);
                return files[files->Length - 1];
            }
        }
        throw gcnew FileNotFoundException("ps4debug-NG payload not found. Copy ps4debug-ng_*.bin into: " + dir);
    }

    bool MainForm::WaitForDebugServer(String^ ip, int port, int timeoutMs)
    {
        DateTime deadline = DateTime::UtcNow.AddMilliseconds(timeoutMs);
        while (DateTime::UtcNow < deadline)
        {
            TcpClient^ probe = gcnew TcpClient();
            try
            {
                IAsyncResult^ pending = probe->BeginConnect(ip, port, nullptr, nullptr);
                if (pending->AsyncWaitHandle->WaitOne(1000))
                {
                    probe->EndConnect(pending);
                    return true;
                }
            }
            catch (Exception^) {}
            finally { probe->Close(); }
            Thread::Sleep(250);
        }
        return false;
    }

    void MainForm::send_payload_btn_Click(Object^, EventArgs^)
    {
        try
        {
            array<Object^>^ args = { ip_box->Text, FindNgPayload(), Convert::ToInt32(port_box->Text) };
            send_payload_btn->Enabled = false;
            msg->ForeColor = Color::Black;
            msg->Text = "Sending payload...";
            payload_worker->RunWorkerAsync(args);
        }
        catch (Exception^ e) { ShowError(e); }
    }

    // Runs in the background so the window stays responsive
    void MainForm::payload_worker_DoWork(Object^, DoWorkEventArgs^ e)
    {
        array<Object^>^ args = safe_cast<array<Object^>^>(e->Argument);
        String^ ip = safe_cast<String^>(args[0]);
        String^ path = safe_cast<String^>(args[1]);

        SendPayload(ip, path, safe_cast<int>(args[2]));
        payload_worker->ReportProgress(0);
        e->Result = WaitForDebugServer(ip, DEBUG_SERVER_PORT, 20000) ? Path::GetFileName(path) : nullptr;
    }

    void MainForm::payload_worker_ProgressChanged(Object^, ProgressChangedEventArgs^)
    {
        msg->Text = "Payload sent, waiting for ps4debug-NG...";
    }

    void MainForm::payload_worker_Completed(Object^, RunWorkerCompletedEventArgs^ e)
    {
        if (closing) { TryFinishClose(); return; }
        send_payload_btn->Enabled = true;
        if (e->Error != nullptr)
        {
            msg->ForeColor = Color::Red;
            msg->Text = "Payload was not sent.";
            ShowError(e->Error);
        }
        else if (e->Result != nullptr)
        {
            msg->ForeColor = Color::Green;
            msg->Text = safe_cast<String^>(e->Result) + " injected successfully!";
        }
        else
        {
            msg->ForeColor = Color::Red;
            msg->Text = String::Format("Payload sent, but port {0} did not open.", (int)DEBUG_SERVER_PORT);
            MessageBox::Show(this, msg->Text + " The payload may not support this firmware.",
                "Send Payload", MessageBoxButtons::OK, MessageBoxIcon::Warning);
        }
    }

    void MainForm::InitCompareTypeList(bool firstScan)
    {
        String^ selected = safe_cast<String^>(compareTypeList->SelectedItem);
        compareTypeList->Items->Clear();

        ScanValueType type = MemoryHelper::GetValueTypeByString(safe_cast<String^>(valueTypeList->SelectedItem));
        bool isText = type == ScanValueType::HEX_TYPE || type == ScanValueType::STRING_TYPE;
        bool isFloat = type == ScanValueType::FLOAT_TYPE || type == ScanValueType::DOUBLE_TYPE;
        if (type == ScanValueType::POINTER_TYPE)
            throw gcnew Exception("GetStringOfValueType!!!");

        if (firstScan)
        {
            hex_box->Enabled = !isText;
            if (isText) hex_box->Checked = false;
        }

        if (isText)
            compareTypeList->Items->Add(CONSTANT::EXACT_VALUE);
        else
        {
            compareTypeList->Items->Add(CONSTANT::EXACT_VALUE);
            if (isFloat) compareTypeList->Items->Add(CONSTANT::FUZZY_VALUE);
            if (!firstScan)
            {
                compareTypeList->Items->Add(CONSTANT::INCREASED_VALUE);
                compareTypeList->Items->Add(CONSTANT::INCREASED_VALUE_BY);
                compareTypeList->Items->Add(CONSTANT::DECREASED_VALUE);
                compareTypeList->Items->Add(CONSTANT::DECREASED_VALUE_BY);
            }
            compareTypeList->Items->Add(CONSTANT::BIGGER_THAN);
            compareTypeList->Items->Add(CONSTANT::SMALLER_THAN);
            if (firstScan)
            {
                compareTypeList->Items->Add(CONSTANT::BETWEEN_VALUE);
                compareTypeList->Items->Add(CONSTANT::UNKNOWN_INITIAL_VALUE);
            }
            else
            {
                compareTypeList->Items->Add(CONSTANT::CHANGED_VALUE);
                compareTypeList->Items->Add(CONSTANT::UNCHANGED_VALUE);
                compareTypeList->Items->Add(CONSTANT::BETWEEN_VALUE);
            }
        }

        compareTypeList->SelectedIndex = Math::Max(0, compareTypeList->Items->IndexOf(selected == nullptr ? "" : selected));
    }

    void MainForm::valueTypeList_SelectedIndexChanged(Object^, EventArgs^)
    {
        InitCompareTypeList(true);
        NormalizeSearchBox(value_box);
        NormalizeSearchBox(value_1_box);
    }

    void MainForm::compareList_SelectedIndexChanged(Object^, EventArgs^)
    {
        bool between = safe_cast<String^>(compareTypeList->SelectedItem) == CONSTANT::BETWEEN_VALUE;
        value_1_box->Visible = between;
        value_label->Visible = between;
        and_label->Visible = between;
        value_box->Width = (between ? and_label->Left - 4 : hex_box->Left - 4) - value_box->Left;
    }

}
