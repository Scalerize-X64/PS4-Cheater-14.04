#pragma once
#include "Theme.h"
#include "PointerList.h"
#include "MemoryHelper.h"

namespace PS4_Cheater
{
    using namespace System;
    using namespace System::Collections::Generic;
    using namespace System::ComponentModel;
    using namespace System::Windows::Forms;

    ref class MainForm;

    public ref class PointerFinder : Form
    {
    private:
        ref class Args
        {
        public:
            UInt64 Address;
            List<int>^ Range;
            Args(UInt64 address, List<int>^ range) : Address(address), Range(range) {}
        };

        ref class RowUpdate
        {
        public:
            List<long long>^ PathOffset;
            List<Pointer>^ PathAddress;
            int SectionID;
            RowUpdate(List<long long>^ offsets, List<Pointer>^ addresses, int sectionID)
                : PathOffset(gcnew List<long long>(offsets)),
                  PathAddress(gcnew List<Pointer>(addresses)), SectionID(sectionID) {}
        };

        int result_counter = 0;

        PointerList^ pointerList = gcnew PointerList();
        List<PointerResult^>^ pointerResults = gcnew List<PointerResult^>();
        ProcessManager^ processManager;
        MappedSectionList^ pointerSections;
        MemoryHelper^ helper;
        MainForm^ mainForm;
        int processID;
        bool closeWhenIdle;
        UInt64 startAddress;
        bool fast_scan = true;
        bool confirmation;

        ToolStripProgressBar^ progress_bar;
        ToolStripStatusLabel^ msg;
        TextBox^ address_box;
        Button^ find_btn;
        DomainUpDown^ level_updown;
        DataGridView^ pointer_list_view;
        CheckBox^ fast_scan_box;
        BackgroundWorker^ first_worker;
        BackgroundWorker^ next_worker;

    public:
        // The C# constructor also took the cheat grid, but never used it
        PointerFinder(MainForm^ owner, UInt64 address, String^ dataType, ProcessManager^ manager)
        {
            processManager = manager;
            processID = Util::DefaultProcessID;
            pointerSections = manager->MappedSectionList->CloneSnapshot();
            helper = gcnew MemoryHelper(false, processID);
            helper->InitMemoryHandler(dataType, CONSTANT::EXACT_VALUE, true);
            mainForm = owner;
            startAddress = address;
            InitializeComponent();
        }

    private:
        void Form_Load(Object^, EventArgs^)
        {
            address_box->Text = NumberText::Address(startAddress);
            for (int i = 1; i <= 20; ++i)
                level_updown->Items->Add(i);
            level_updown->SelectedIndex = 9;
            pointerList->NewPathGeneratedEvent +=
                gcnew PointerList::NewPathGeneratedHandler(this, &PointerFinder::OnNewPath);
        }

        void OnNewPath(PointerList^, List<long long>^ offsets, List<Pointer>^ addresses)
        {
            if (addresses == nullptr || offsets == nullptr || offsets->Count == 0 ||
                addresses->Count < offsets->Count) return;
            int baseID = pointerSections->GetMappedSectionID(addresses[offsets->Count - 1].Address);
            if (baseID < 0) return;
            if (fast_scan && !pointerSections[baseID]->Name->StartsWith("executable"))
                return;
            first_worker->ReportProgress(95, gcnew RowUpdate(offsets, addresses, baseID));
        }

        void find_btn_Click(Object^, EventArgs^)
        {
            if (find_btn->Text != "First Scan")
            {
                pointerList->Stop = true;
                if (first_worker->IsBusy) first_worker->CancelAsync();
                find_btn->Text = "First Scan";
                return;
            }
            if (first_worker->IsBusy || next_worker->IsBusy) return;

            UInt64 address;
            try { address = NumberText::ParseAddress(address_box->Text); }
            catch (Exception^ ex) { MessageBox::Show("Invalid address: " + ex->Message); return; }
            int level = level_updown->SelectedIndex + 1;

            pointerResults->Clear();
            pointerList->Clear();
            result_counter = 0;
            pointerList->Stop = false;

            List<int>^ range = gcnew List<int>();
            pointer_list_view->Rows->Clear();
            pointer_list_view->Columns->Clear();
            for (int i = 0; i < level; ++i)
            {
                range->Add(8 * 1024);
                AddColumn("Offset " + (i + 1).ToString());
            }
            if (level > 0)
            {
                AddColumn("Base Address");
                AddColumn("Base Section");
            }

            find_btn->Text = "Stop";
            first_worker->RunWorkerAsync(gcnew Args(address, range));
        }

        void AddColumn(String^ name)
        {
            int i = pointer_list_view->Columns->Add(name, name);
            pointer_list_view->Columns[i]->SortMode = DataGridViewColumnSortMode::NotSortable;
        }

        void next_btn_Click(Object^, EventArgs^)
        {
            if (first_worker->IsBusy || next_worker->IsBusy) return;
            if (!confirmation)
            {
                confirmation = true;
                MessageBox::Show("Verify if you're connected!");
                return;
            }
            UInt64 address;
            try { address = NumberText::ParseAddress(address_box->Text); }
            catch (Exception^ ex) { MessageBox::Show("Invalid address: " + ex->Message); confirmation = false; return; }
            result_counter = 0;
            pointerList->Stop = false;
            next_worker->RunWorkerAsync(gcnew Args(address, nullptr));
            confirmation = false;
        }

        // Reads all sections into the pointer list; progress runs from 0 to "span"
        void ReadPointers(BackgroundWorker^ worker, int span)
        {
            worker->ReportProgress(0);
            int count = pointerSections->Count;
            for (int i = 0; i < count; ++i)
            {
                if (worker->CancellationPending) break;
                MappedSection^ section = pointerSections[i];
                if (section->Name->StartsWith("libSce")) continue;
                section->PointerSearchInit(pointerSections, helper, pointerList);
                worker->ReportProgress((int)(((float)i / count) * span));
            }
        }

        void first_DoWork(Object^, DoWorkEventArgs^ e)
        {
            ReadPointers(first_worker, 80);
            if (first_worker->CancellationPending) { e->Cancel = true; return; }

            first_worker->ReportProgress(80);
            pointerList->Init();
            first_worker->ReportProgress(90);

            Args^ args = safe_cast<Args^>(e->Argument);
            pointerList->FindPointerList(args->Address, args->Range);
            if (first_worker->CancellationPending) { e->Cancel = true; return; }
            first_worker->ReportProgress(100);
        }

        void first_ProgressChanged(Object^, ProgressChangedEventArgs^ e)
        {
            progress_bar->Value = e->ProgressPercentage;
            if (e->UserState == nullptr) return;

            RowUpdate^ update = safe_cast<RowUpdate^>(e->UserState);
            List<long long>^ offsets = update->PathOffset;
            List<Pointer>^ addresses = update->PathAddress;
            try
            {
                UInt64 baseOffset = addresses[offsets->Count - 1].Address
                    - pointerSections[update->SectionID]->Start;
                pointerResults->Add(gcnew PointerResult(update->SectionID, baseOffset, offsets));

                if (result_counter < 2000)
                {
                    int index = pointer_list_view->Rows->Add();
                    DataGridViewCellCollection^ row = pointer_list_view->Rows[index]->Cells;
                    for (int i = 0; i < offsets->Count; ++i)
                        row[i]->Value = NumberText::Signed(offsets[i], "X");
                    if (offsets->Count > 0)
                    {
                        UInt64 last = addresses[addresses->Count - 1].Address;
                        row[row->Count - 2]->Value = NumberText::Address(last);
                        row[row->Count - 1]->Value = pointerSections->GetSectionName(
                            pointerSections->GetMappedSectionID(last));
                    }
                }
                ++result_counter;
                if (result_counter % 1024 == 0)
                    msg->Text = result_counter.ToString() + " results";
            }
            catch (Exception^ ex)
            {
                MessageBox::Show(ex->Message);
            }
        }

        void first_Completed(Object^, RunWorkerCompletedEventArgs^ e)
        {
            if (e->Error != nullptr)
                msg->Text = e->Error->GetBaseException()->Message;
            else if (e->Cancelled)
                msg->Text = "Scan cancelled.";
            else
                msg->Text = result_counter.ToString() + " results";
            find_btn->Text = "First Scan";
            if (closeWhenIdle && !next_worker->IsBusy) Close();
        }

        void next_DoWork(Object^, DoWorkEventArgs^ e)
        {
            Args^ args = safe_cast<Args^>(e->Argument);
            result_counter = 0;
            pointerList->Clear();
            ReadPointers(next_worker, 30);
            if (next_worker->CancellationPending) { e->Cancel = true; return; }

            next_worker->ReportProgress(30);
            pointerList->Init();
            next_worker->ReportProgress(50);

            List<PointerResult^>^ kept = gcnew List<PointerResult^>();
            for (int i = 0; i < pointerResults->Count; ++i)
            {
                if (next_worker->CancellationPending) { e->Cancel = true; return; }
                if (i % 100 == 0)
                    next_worker->ReportProgress((int)(50 * (float)i / pointerResults->Count) + 50);
                PointerResult^ result = pointerResults[i];
                if (pointerList->GetTailAddress(result, pointerSections) == args->Address)
                    kept->Add(result);
            }
            result_counter = kept->Count;
            e->Result = kept;
            next_worker->ReportProgress(100);
        }

        void next_ProgressChanged(Object^, ProgressChangedEventArgs^ e)
        {
            msg->Text = result_counter.ToString() + " results";
            progress_bar->Value = e->ProgressPercentage;
        }

        // Rows are filled here, on the UI thread; the original did it from the worker thread
        void next_Completed(Object^, RunWorkerCompletedEventArgs^ e)
        {
            if (e->Error == nullptr && e->Result != nullptr)
            {
                pointerResults = safe_cast<List<PointerResult^>^>(e->Result);
                pointer_list_view->Rows->Clear();
                for (int i = 0; i < pointerResults->Count && i < 2000; ++i)
                {
                    PointerResult^ result = pointerResults[i];
                    int index = pointer_list_view->Rows->Add();
                    DataGridViewCellCollection^ row = pointer_list_view->Rows[index]->Cells;
                    for (int j = 0; j < result->Offsets->Length; ++j)
                        row[j]->Value = NumberText::Signed(result->Offsets[j], "X");
                    if (result->Offsets->Length > 0)
                    {
                        row[row->Count - 2]->Value =
                            NumberText::Address(result->GetBaseAddress(pointerSections));
                        row[row->Count - 1]->Value =
                            pointerSections->GetSectionName(result->BaseSectionID);
                    }
                }
            }
            if (e->Error != nullptr)
                msg->Text = e->Error->GetBaseException()->Message;
            else if (e->Cancelled)
                msg->Text = "Scan cancelled.";
            else
                msg->Text = pointerResults->Count.ToString() + " results";
            if (closeWhenIdle && !first_worker->IsBusy) Close();
        }

        void PointerFinder_FormClosing(Object^, FormClosingEventArgs^ e)
        {
            if (first_worker->IsBusy || next_worker->IsBusy)
            {
                e->Cancel = true;
                closeWhenIdle = true;
                pointerList->Stop = true;
                if (first_worker->IsBusy) first_worker->CancelAsync();
                if (next_worker->IsBusy) next_worker->CancelAsync();
                msg->Text = "Stopping pointer scan before closing...";
            }
        }

        void CellDoubleClick(Object^ sender, DataGridViewCellEventArgs^ e);

        void fast_scan_box_CheckedChanged(Object^, EventArgs^) { fast_scan = fast_scan_box->Checked; }

        void Place(Control^ control, String^ text, int x, int y, int width, int height)
        {
            control->Text = text;
            control->Location = System::Drawing::Point(x, y);
            control->Size = System::Drawing::Size(width, height);
            Controls->Add(control);
        }

        BackgroundWorker^ MakeWorker()
        {
            BackgroundWorker^ worker = gcnew BackgroundWorker();
            worker->WorkerReportsProgress = true;
            worker->WorkerSupportsCancellation = true;
            return worker;
        }

        void InitializeComponent()
        {
            SuspendLayout();
            ClientSize = System::Drawing::Size(851, 421);

            level_updown = gcnew DomainUpDown();
            level_updown->ReadOnly = true;
            Place(level_updown, "", 11, 11, 120, 21);
            Place(gcnew Label(), "Address:", 143, 19, 53, 12);
            address_box = gcnew TextBox();
            Place(address_box, "", 202, 10, 133, 21);
            find_btn = gcnew Button();
            find_btn->Click += gcnew EventHandler(this, &PointerFinder::find_btn_Click);
            Place(find_btn, "First Scan", 351, 8, 96, 23);
            Button^ next_btn = gcnew Button();
            next_btn->Click += gcnew EventHandler(this, &PointerFinder::next_btn_Click);
            Place(next_btn, "Next Scan", 471, 8, 96, 23);
            fast_scan_box = gcnew CheckBox();
            fast_scan_box->Checked = true;
            fast_scan_box->CheckedChanged += gcnew EventHandler(this, &PointerFinder::fast_scan_box_CheckedChanged);
            Place(fast_scan_box, "FastScan", 706, 12, 80, 16);

            pointer_list_view = gcnew DataGridView();
            pointer_list_view->AllowUserToAddRows = false;
            pointer_list_view->AllowUserToDeleteRows = false;
            pointer_list_view->AllowUserToResizeRows = false;
            pointer_list_view->ReadOnly = true;
            pointer_list_view->SelectionMode = DataGridViewSelectionMode::FullRowSelect;
            pointer_list_view->CellDoubleClick +=
                gcnew DataGridViewCellEventHandler(this, &PointerFinder::CellDoubleClick);
            Place(pointer_list_view, "", 0, 37, 851, 362);
            pointer_list_view->Anchor = AnchorStyles::Top | AnchorStyles::Bottom
                | AnchorStyles::Left | AnchorStyles::Right;

            StatusStrip^ status = gcnew StatusStrip();
            progress_bar = gcnew ToolStripProgressBar();
            progress_bar->Size = System::Drawing::Size(600, 16);
            msg = gcnew ToolStripStatusLabel();
            status->Items->Add(progress_bar);
            status->Items->Add(msg);
            Controls->Add(status);

            first_worker = MakeWorker();
            first_worker->DoWork += gcnew DoWorkEventHandler(this, &PointerFinder::first_DoWork);
            first_worker->ProgressChanged += gcnew ProgressChangedEventHandler(this, &PointerFinder::first_ProgressChanged);
            first_worker->RunWorkerCompleted += gcnew RunWorkerCompletedEventHandler(this, &PointerFinder::first_Completed);
            next_worker = MakeWorker();
            next_worker->DoWork += gcnew DoWorkEventHandler(this, &PointerFinder::next_DoWork);
            next_worker->ProgressChanged += gcnew ProgressChangedEventHandler(this, &PointerFinder::next_ProgressChanged);
            next_worker->RunWorkerCompleted += gcnew RunWorkerCompletedEventHandler(this, &PointerFinder::next_Completed);

            AutoScaleDimensions = System::Drawing::SizeF(6.0f, 12.0f);
            AutoScaleMode = System::Windows::Forms::AutoScaleMode::Font;
            Text = "Pointer Finder";
            Load += gcnew EventHandler(this, &PointerFinder::Form_Load);
            FormClosing += gcnew FormClosingEventHandler(this, &PointerFinder::PointerFinder_FormClosing);
            Theme::Apply(this);
            ResumeLayout(false);
            PerformLayout();
        }
    };
}
