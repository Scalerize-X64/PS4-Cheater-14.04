#include "ProcessManager.h"
#include "MemoryHelper.h"
#include "PointerList.h"

using namespace System;
using namespace System::Collections::Generic;
using namespace libdebug;

namespace PS4_Cheater
{
    ref class MappedSectionStartComparer : IComparer<MappedSection^>
    {
    public:
        virtual int Compare(MappedSection^ left, MappedSection^ right)
        {
            if (left == nullptr) return right == nullptr ? 0 : -1;
            if (right == nullptr) return 1;
            return left->Start.CompareTo(right->Start);
        }
    };

    ResultList::ResultList(int elementSize, int elementAlignment)
    {
        if (elementSize <= 0)
            throw gcnew ArgumentOutOfRangeException("elementSize", "Scan values must contain at least one byte.");
        if (elementAlignment <= 0)
            throw gcnew ArgumentOutOfRangeException("elementAlignment", "Scan alignment must be positive.");
        const int maxElementSize = (buffer_size - OFFSET_SIZE - BIT_MAP_SIZE) / 64;
        if (elementSize > maxElementSize)
            throw gcnew ArgumentOutOfRangeException("elementSize",
                "Values larger than 1023 bytes cannot be stored by the compressed scan-result buffer.");

        buffer_list = gcnew List<array<Byte>^>();
        buffer_list->Add(gcnew array<Byte>(buffer_size));
        element_size = elementSize;
        element_alignment = elementAlignment;
    }

    int ResultList::bit_count(UInt64 data, int end)
    {
        int sum = 0;
        for (int i = 0; i <= end; ++i)
            if ((data & (1ULL << i)) != 0) ++sum;
        return sum;
    }

    int ResultList::bit_position(UInt64 data, int pos)
    {
        int sum = 0;
        for (int i = 0; i <= 63; ++i)
        {
            if ((data & (1ULL << i)) != 0)
            {
                if (sum == pos) return i;
                ++sum;
            }
        }
        return -1;
    }

    void ResultList::Add(UInt32 memoryAddressOffset, array<Byte>^ memoryValue)
    {
        if (memoryValue == nullptr || memoryValue->Length != element_size)
            throw gcnew Exception("Invalid address!");

        array<Byte>^ dense = buffer_list[buffer_id];
        UInt32 base = BitConverter::ToUInt32(dense, buffer_tag_offset);
        UInt64 bitMap = BitConverter::ToUInt64(dense, buffer_tag_offset + OFFSET_SIZE);

        if (base > memoryAddressOffset)
            throw gcnew Exception("Invalid address!");

        if (bitMap == 0)
        {
            base = memoryAddressOffset;
            Buffer::BlockCopy(BitConverter::GetBytes(memoryAddressOffset), 0, dense, buffer_tag_offset, OFFSET_SIZE);
        }

        int bit = (int)(memoryAddressOffset - base) / element_alignment;
        if (bit < 64)
        {
            dense[buffer_tag_offset + OFFSET_SIZE + bit / 8] |= (Byte)(1 << (bit % 8));
            Buffer::BlockCopy(memoryValue, 0, dense,
                buffer_tag_offset + OFFSET_SIZE + BIT_MAP_SIZE + element_size * buffer_tag_elem_count, element_size);
            ++buffer_tag_elem_count;
        }
        else
        {
            buffer_tag_offset += OFFSET_SIZE + BIT_MAP_SIZE + element_size * buffer_tag_elem_count;

            // Allocate a new page
            if (buffer_tag_offset + OFFSET_SIZE + BIT_MAP_SIZE + element_size * 64 >= buffer_size)
            {
                buffer_list->Add(gcnew array<Byte>(buffer_size));
                ++buffer_id;
                buffer_tag_offset = 0;
                buffer_tag_elem_count = 0;
                dense = buffer_list[buffer_id];
            }

            Buffer::BlockCopy(BitConverter::GetBytes(memoryAddressOffset), 0, dense, buffer_tag_offset, OFFSET_SIZE);
            dense[buffer_tag_offset + OFFSET_SIZE] = 1;
            Buffer::BlockCopy(memoryValue, 0, dense, buffer_tag_offset + OFFSET_SIZE + BIT_MAP_SIZE, element_size);
            buffer_tag_elem_count = 1;
        }
        count++;
    }

    void ResultList::Clear()
    {
        count = 0;
        buffer_tag_offset = 0;
        buffer_tag_elem_count = 0;
        buffer_id = 0;
        iterator = 0;
        buffer_list->Clear();
        buffer_list->Add(gcnew array<Byte>(buffer_size));
    }

    void ResultList::Get(UInt32% memoryAddressOffset, array<Byte>^% memoryValue)
    {
        if (iterator >= count) throw gcnew InvalidOperationException("No scan result is available at the current iterator.");
        array<Byte>^ dense = buffer_list[buffer_id];
        memoryValue = gcnew array<Byte>(element_size);

        UInt32 base = BitConverter::ToUInt32(dense, buffer_tag_offset);
        UInt64 bitMap = BitConverter::ToUInt64(dense, buffer_tag_offset + OFFSET_SIZE);
        memoryAddressOffset = (UInt32)(bit_position(bitMap, buffer_tag_elem_count) * element_alignment) + base;
        Buffer::BlockCopy(dense, buffer_tag_offset + OFFSET_SIZE + BIT_MAP_SIZE + element_size * buffer_tag_elem_count,
            memoryValue, 0, element_size);
    }

    void ResultList::Set(array<Byte>^ memoryValue)
    {
        if (memoryValue == nullptr || memoryValue->Length != element_size)
            throw gcnew ArgumentException("The replacement scan value has an invalid length.");
        if (iterator >= count || buffer_id < 0 || buffer_id >= buffer_list->Count)
            throw gcnew InvalidOperationException("No scan result is available at the current iterator.");
        Buffer::BlockCopy(memoryValue, 0, buffer_list[buffer_id],
            buffer_tag_offset + OFFSET_SIZE + BIT_MAP_SIZE + element_size * buffer_tag_elem_count, element_size);
    }

    void ResultList::Begin()
    {
        iterator = 0;
        buffer_tag_offset = 0;
        buffer_tag_elem_count = 0;
        buffer_id = 0;
    }

    void ResultList::Next()
    {
        ++iterator;

        array<Byte>^ dense = buffer_list[buffer_id];
        UInt64 bitMap = BitConverter::ToUInt64(dense, buffer_tag_offset + OFFSET_SIZE);
        ++buffer_tag_elem_count;

        if (bit_count(bitMap, 63) <= buffer_tag_elem_count)
        {
            buffer_tag_offset += OFFSET_SIZE + BIT_MAP_SIZE + element_size * buffer_tag_elem_count;
            if (buffer_tag_offset + OFFSET_SIZE + BIT_MAP_SIZE + element_size * 64 >= buffer_size)
            {
                ++buffer_id;
                buffer_tag_offset = 0;
            }
            buffer_tag_elem_count = 0;
        }
    }

    void MappedSection::UpdateResultList(ProcessManager^ processManager, MemoryHelper^ memoryHelper,
        String^ value0, String^ value1, bool isHex, bool newScan, int threadId,
        System::ComponentModel::BackgroundWorker^ worker)
    {
        if (!Check)
        {
            ResultList = nullptr;
            return;
        }
        if (memoryHelper == nullptr || memoryHelper->Length <= 0 || memoryHelper->Alignment <= 0)
            throw gcnew InvalidOperationException("The memory scan is not initialized with a valid value type.");

        PS4_Cheater::ResultList^ newList =
            gcnew PS4_Cheater::ResultList(memoryHelper->Length, memoryHelper->Alignment);

        // Next Scan has nothing to read in a section without candidates, including
        // one that was enabled after the initial scan.
        if (!newScan && (ResultList == nullptr || ResultList->Count == 0))
        {
            ResultList = newList;
            return;
        }

        array<Byte>^ first = nullptr;
        if (memoryHelper->ParseFirstValue)
        {
            MemoryHelper::StringToBytesHandler^ parser = isHex ? memoryHelper->HexStringToBytes : memoryHelper->StringToBytes;
            if (parser == nullptr) throw gcnew InvalidOperationException("The selected value type cannot be parsed in the requested format.");
            first = parser(value0);
            if (first == nullptr || first->Length != memoryHelper->Length)
                throw gcnew FormatException("The first scan value does not match the selected data type.");
        }

        array<Byte>^ second = nullptr;
        if (memoryHelper->ParseSecondValue)
        {
            MemoryHelper::StringToBytesHandler^ parser = isHex ? memoryHelper->HexStringToBytes : memoryHelper->StringToBytes;
            if (parser == nullptr) throw gcnew InvalidOperationException("The selected value type cannot be parsed in the requested format.");
            second = parser(value1);
            if (second == nullptr || second->Length != memoryHelper->Length)
                throw gcnew FormatException("The second scan value does not match the selected data type.");
        }

        if (!newScan)
        {
            RescanResults(memoryHelper, first, second, newList, threadId, worker);
            ResultList = newList;
            return;
        }

        UInt64 address = Start;
        UInt32 baseAddress = 0;
        int remaining = Length;
        const int chunk = 1024 * 1024 * 128;

        while (remaining > 0)
        {
            int current = Math::Min(chunk, remaining);
            int overlap = Math::Min(Math::Max(memoryHelper->Length - 1, 0), remaining - current);
            int readLength = current + overlap;
            array<Byte>^ buffer = memoryHelper->ReadMemory(address, readLength, threadId);

            memoryHelper->CompareWithMemoryBufferNewScanner(first, second, buffer, newList, baseAddress, current);

            remaining -= current;
            address += (UInt64)current;
            baseAddress += (UInt32)current;
        }
        ResultList = newList;
    }

    // Reads only where earlier results are. Results close together share one read,
    // because a round trip to the console costs far more than a few extra bytes.
    void MappedSection::RescanResults(MemoryHelper^ memoryHelper, array<Byte>^ value0, array<Byte>^ value1,
        PS4_Cheater::ResultList^ newList, int threadId, System::ComponentModel::BackgroundWorker^ worker)
    {
        const UInt32 maxGap = 4096;             // results further apart than this are read separately
        const UInt32 maxBlock = 1024 * 1024;    // largest single read
        int size = memoryHelper->Length;
        List<UInt32>^ offsets = gcnew List<UInt32>();
        List<array<Byte>^>^ oldValues = gcnew List<array<Byte>^>();
        array<Byte>^ newValue = gcnew array<Byte>(size);

        ResultList->Begin();
        while (!ResultList->End())
        {
            if (worker != nullptr && worker->CancellationPending) return;

            offsets->Clear();
            oldValues->Clear();
            while (!ResultList->End())
            {
                UInt32 offset = 0;
                array<Byte>^ oldValue = nullptr;
                ResultList->Get(offset, oldValue);
                if (offsets->Count > 0 && (offset - offsets[offsets->Count - 1] > maxGap
                    || offset - offsets[0] + size > maxBlock))
                    break;   // starts the next block
                offsets->Add(offset);
                oldValues->Add(oldValue);
                ResultList->Next();
            }

            UInt32 blockStart = offsets[0];
            int blockLength = (int)(offsets[offsets->Count - 1] - blockStart) + size;
            array<Byte>^ buffer = memoryHelper->ReadMemory(Start + blockStart, blockLength, threadId);

            for (int i = 0; i < offsets->Count; ++i)
            {
                Buffer::BlockCopy(buffer, (int)(offsets[i] - blockStart), newValue, 0, size);
                if (memoryHelper->Comparer(value0, value1, oldValues[i], newValue))
                    newList->Add(offsets[i], newValue);
            }
        }
    }

    void MappedSection::PointerSearchInit(MappedSectionList^ sections, MemoryHelper^ memoryHelper,
        PointerList^ pointerList)
    {
        UInt64 address = Start;
        int length = Length;
        const int chunk = 1024 * 1024 * 128;

        while (length != 0)
        {
            int current = Math::Min(chunk, length);
            int overlap = Math::Min(7, length - current);
            array<Byte>^ buffer = memoryHelper->ReadMemory(address, current + overlap);
            memoryHelper->CompareWithMemoryBufferPointerScanner(
                sections, buffer, pointerList, address, current);
            length -= current;
            address += (UInt64)current;
        }
    }

    int MappedSectionList::FindSectionID(UInt64 address)
    {
        int low = 0;
        int high = sections->Count - 1;

        while (low <= high)
        {
            int middle = (low + high) / 2;
            if (address >= sections[middle]->Start + (UInt64)sections[middle]->Length)
                low = middle + 1;
            else if (address < sections[middle]->Start)
                high = middle - 1;
            else
                return middle;
        }
        return -1;
    }

    int MappedSectionList::GetMappedSectionID(UInt64 address)
    {
        UInt64 start = 0;
        UInt64 end = 0;

        if (sections->Count > 0)
        {
            MappedSection^ last = sections[sections->Count - 1];
            start = sections[0]->Start;
            end = last->Start + (UInt64)last->Length;
        }

        if (start > address || end < address)
            return -1;

        return FindSectionID(address);
    }

    MappedSection^ MappedSectionList::GetMappedSection(UInt64 address)
    {
        int id = GetMappedSectionID(address);
        return id < 0 ? nullptr : sections[id];
    }

    void MappedSectionList::SectionCheck(int idx, bool isChecked)
    {
        if (idx < 0 || idx >= sections->Count)
            throw gcnew ArgumentOutOfRangeException("idx");
        MappedSection^ section = sections[idx];
        if (section->Check == isChecked) return;
        section->Check = isChecked;
        if (isChecked)
            TotalMemorySize += (UInt64)section->Length;
        else
            TotalMemorySize = TotalMemorySize >= (UInt64)section->Length
                ? TotalMemorySize - (UInt64)section->Length : 0;
    }

    String^ MappedSectionList::GetSectionName(int idx)
    {
        if (idx < 0 || idx >= sections->Count)
            return "section unavailable";

        MappedSection^ s = sections[idx];
        return s->Name + "-" + String::Format("0x{0:X}", s->Prot) + "-"
            + String::Format("0x{0:X}", s->Start) + "-" + (s->Length / 1024).ToString() + "KB";
    }

    List<MappedSection^>^ MappedSectionList::GetMappedSectionList(String^ name, int prot)
    {
        List<MappedSection^>^ result = gcnew List<MappedSection^>();
        if (String::IsNullOrWhiteSpace(name)) name = String::Empty;
        for each (MappedSection^ s in sections)
            if (s != nullptr && s->Prot == (UInt32)prot && s->Name != nullptr && s->Name->StartsWith(name))
                result->Add(s);
        return result;
    }

    void MappedSectionList::InitMemorySectionList(ProcessMap^ pm)
    {
        sections->Clear();
        TotalMemorySize = 0;
        if (pm == nullptr || pm->entries == nullptr) return;

        for each (MemoryEntry^ entry in pm->entries)
        {
            if (entry == nullptr || (entry->prot & 0x1) != 0x1)
                continue;

            if (entry->end <= entry->start)
                continue;

            UInt64 length = entry->end - entry->start;
            UInt64 start = entry->start;
            // Keep a mapped entry intact whenever it fits in the section's int Length.
            // UpdateResultList and PointerSearchInit already stream it in 128 MiB chunks.
            const UInt64 maxSectionLength = 0x7FFFFFFFULL;
            int idx = 0;

            while (length != 0)
            {
                UInt64 current = Math::Min(maxSectionLength, length);
                length -= current;

                MappedSection^ s = gcnew MappedSection();
                s->Start = start;
                s->Length = (int)current;
                String^ entryName = String::IsNullOrWhiteSpace(entry->name) ? "<unnamed>" : entry->name;
                s->Name = entryName + "[" + idx + "]";
                s->Check = false;
                s->Prot = entry->prot;
                sections->Add(s);

                start += current;
                ++idx;
            }
        }

        // libdebug normally returns ordered mappings, but keep address lookup correct
        // even if a firmware build returns them in a different order.
        sections->Sort(gcnew MappedSectionStartComparer());
    }

    UInt64 MappedSectionList::TotalResultCount()
    {
        UInt64 total = 0;
        for each (MappedSection^ s in sections)
            if (s->Check && s->ResultList != nullptr)
                total += (UInt64)s->ResultList->Count;
        return total;
    }

    void MappedSectionList::ClearResultList()
    {
        for each (MappedSection^ s in sections)
            if (s->ResultList != nullptr)
                s->ResultList->Clear();
    }

    void MappedSectionList::Clear()
    {
        sections->Clear();
        TotalMemorySize = 0;
    }

    MappedSectionList^ MappedSectionList::CloneSnapshot()
    {
        MappedSectionList^ snapshot = gcnew MappedSectionList();
        for each (MappedSection^ source in sections)
        {
            MappedSection^ copy = gcnew MappedSection();
            copy->Start = source->Start;
            copy->Length = source->Length;
            copy->Name = source->Name;
            copy->Check = source->Check;
            copy->Prot = source->Prot;
            copy->ResultList = nullptr;
            snapshot->sections->Add(copy);
        }
        snapshot->TotalMemorySize = TotalMemorySize;
        return snapshot;
    }

    Nullable<ProcessInfo> ProcessManager::GetProcessInfo(String^ processName)
    {
        ProcessList^ list = MemoryHelper::GetProcessList();
        if (list == nullptr || list->processes == nullptr)
            return Nullable<ProcessInfo>();
        for each (libdebug::Process^ process in list->processes)
            if (process != nullptr && process->name == processName)
                return MemoryHelper::GetProcessInfo(process->pid);
        return Nullable<ProcessInfo>();
    }

    String^ ProcessManager::GetProcessName(int idx)
    {
        ProcessList^ list = MemoryHelper::GetProcessList();
        if (list == nullptr || list->processes == nullptr || idx < 0 || idx >= list->processes->Length)
            return String::Empty;
        return list->processes[idx] == nullptr ? String::Empty : list->processes[idx]->name;
    }
}
