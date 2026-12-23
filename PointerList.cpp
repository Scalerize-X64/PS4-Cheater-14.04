#include "PointerList.h"

using namespace System;
using namespace System::IO;
using namespace System::Collections::Generic;

namespace PS4_Cheater
{
    int PointerList::BinarySearchByAddressExact(List<Pointer>^ list, UInt64 address)
    {
        int low = 0;
        int high = list->Count - 1;
        while (low <= high)
        {
            int middle = low + (high - low) / 2;
            if (list[middle].Address < address) low = middle + 1;
            else if (list[middle].Address > address) high = middle - 1;
            else return middle;
        }
        return -1;
    }

    // Returns the final item whose address is <= the requested address.
    int PointerList::BinarySearchByAddressFloor(List<Pointer>^ list, UInt64 address)
    {
        int low = 0;
        int high = list->Count - 1;
        int best = -1;
        while (low <= high)
        {
            int middle = low + (high - low) / 2;
            if (list[middle].Address <= address)
            {
                best = middle;
                low = middle + 1;
            }
            else high = middle - 1;
        }
        return best;
    }

    int PointerList::BinarySearchByValue(List<Pointer>^ list, UInt64 value)
    {
        int low = 0;
        int high = list->Count - 1;
        while (low <= high)
        {
            int middle = (low + high) / 2;
            if (value > list[middle].PointerValue) low = middle + 1;
            else if (value < list[middle].PointerValue) high = middle - 1;
            else return middle;
        }
        return -1;
    }

    UInt64 PointerList::GetTailAddress(PointerResult^ result, MappedSectionList^ sections)
    {
        UInt64 tail = result->GetBaseAddress(sections);

        if (result->Offsets->Length > 0)
        {
            int j = 0;
            Pointer pointer;
            int exactIndex = BinarySearchByAddressExact(byAddress, tail);
            if (exactIndex < 0) return 0;
            pointer = byAddress[exactIndex];
            tail = pointer.PointerValue;
            for (j = 0; j < result->Offsets->Length - 1; ++j)
            {
                UInt64 pointerAddress = (UInt64)((long long)tail + result->Offsets[j]);
                int exactIndex = BinarySearchByAddressExact(byAddress, pointerAddress);
                if (exactIndex < 0) return 0;
                pointer = byAddress[exactIndex];
                tail = pointer.PointerValue;
            }
            tail = (UInt64)((long long)tail + result->Offsets[j]);
        }
        return tail;
    }

    List<Pointer>^ PointerList::GetPointerListByValue(UInt64 value)
    {
        List<Pointer>^ found = gcnew List<Pointer>();
        int start = BinarySearchByValue(byValue, value);
        if (start < 0) return found;

        while (start > 0 && byValue[start - 1].PointerValue == value)
            --start;

        for (int i = start; i < byValue->Count && byValue[i].PointerValue == value; ++i)
            found->Add(byValue[i]);

        return found;
    }

    int PointerList::GetPointerByAddress(UInt64 address, Pointer% pointer)
    {
        int index = BinarySearchByAddressExact(byAddress, address);
        if (index >= 0) pointer = byAddress[index];
        return index;
    }

    void PointerList::FindPaths(List<long long>^ pathOffset, List<Pointer>^ pathAddress,
        UInt64 address, List<int>^ range, int level)
    {
        if (Stop || generatedPaths >= MAX_GENERATED_PATHS)
        {
            Stop = true;
            return;
        }
        if (range == nullptr || level < 0) return;

        if (level < range->Count)
        {
            int index = BinarySearchByAddressFloor(byAddress, address);
            int counter = 0;

            for (int i = index; i >= 0 && !Stop; i--)
            {
                if (address >= byAddress[i].Address &&
                    address - byAddress[i].Address > (UInt64)Math::Max(range[level], 0)) break;

                List<Pointer>^ list = GetPointerListByValue(byAddress[i].Address);
                if (list->Count == 0) continue;

                pathOffset->Add((long long)(address - byAddress[i].Address));
                const int maxPointerCount = 15;
                int current = 0;
                bool inNewLevel = false;

                for (int j = 0; j < list->Count; ++j)
                {
                    bool inStack = false;
                    for (int k = 0; k < pathAddress->Count; ++k)
                    {
                        if (pathAddress[k].PointerValue == list[j].PointerValue ||
                            pathAddress[k].Address == list[j].Address)
                        {
                            inStack = true;
                            break;
                        }
                    }
                    if (inStack) continue;

                    inNewLevel = true;
                    if (current >= maxPointerCount) break;
                    ++current;

                    pathAddress->Add(list[j]);
                    FindPaths(pathOffset, pathAddress, list[j].Address, range, level + 1);
                    pathAddress->RemoveAt(pathAddress->Count - 1);
                }

                pathOffset->RemoveAt(pathOffset->Count - 1);

                if (counter >= 1) break;
                if (inNewLevel) ++counter;
            }
        }

        if (Stop) return;
        if (pathOffset->Count > 0 && NewPathGeneratedEvent != nullptr)
        {
            ++generatedPaths;
            NewPathGeneratedEvent(this, pathOffset, pathAddress);
            if (generatedPaths >= MAX_GENERATED_PATHS)
                Stop = true;
        }
    }

    void PointerList::Save()
    {
        array<String^>^ lines = gcnew array<String^>(byAddress->Count);
        for (int i = 0; i < byAddress->Count; ++i)
            lines[i] = byAddress[i].Address.ToString() + " " + byAddress[i].PointerValue.ToString();
        File::WriteAllLines("D:\\name.txt", lines);
    }

    void PointerList::Load()
    {
        Clear();
        for each (String^ line in File::ReadAllLines("D:\\name.txt"))
        {
            array<wchar_t>^ space = { L' ' };
            array<String^>^ parts = line->Split(space, StringSplitOptions::RemoveEmptyEntries);
            UInt64 address, value;
            if (parts->Length < 2 || !UInt64::TryParse(parts[0], address) ||
                !UInt64::TryParse(parts[1], value))
                continue;
            Add(Pointer(address, value));
        }
        Init();
    }

    void PointerList::Init()
    {
        byAddress->Sort(gcnew ComparerByAddress());
        byValue->Sort(gcnew ComparerByPointerValue());
    }
}
