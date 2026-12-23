#include "PointerFinder.h"
#include "MainForm.h"

using namespace System;
using namespace System::Collections::Generic;
using namespace System::Windows::Forms;

namespace PS4_Cheater
{
    // Lives here because it needs the full MainForm declaration
    void PointerFinder::CellDoubleClick(Object^, DataGridViewCellEventArgs^ e)
    {
        if (e->RowIndex < 0) return;
        if (first_worker->IsBusy || next_worker->IsBusy)
        {
            MessageBox::Show("Wait for the pointer scan to finish before creating a cheat.");
            return;
        }

        try
        {
            if (e->RowIndex >= pointerResults->Count) return;
            if (processID != Util::DefaultProcessID)
            {
                MessageBox::Show("The selected process changed. Run Pointer Finder again for the new process.");
                return;
            }
            PointerResult^ result = pointerResults[e->RowIndex];
            UInt64 baseAddress = result->GetBaseAddress(pointerSections);
            UInt64 tail = pointerList->GetTailAddress(result, pointerSections);
            if (baseAddress == 0 || tail == 0)
            {
                MessageBox::Show("This pointer chain is no longer valid.");
                return;
            }
            String^ data = helper->BytesToString(helper->GetBytesByType(tail));
            String^ dataType = MemoryHelper::GetStringOfValueType(helper->ValueType);
            mainForm->new_pointer_cheat(baseAddress, gcnew List<long long>(result->Offsets),
                dataType, data, false, "");
        }
        catch (Exception^ ex) { MessageBox::Show("Could not create pointer cheat: " + ex->Message); }
    }
}
