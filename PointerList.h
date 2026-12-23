#pragma once
#include "PointerResult.h"

namespace PS4_Cheater
{
    using namespace System;
    using namespace System::Collections::Generic;

    [System::Runtime::InteropServices::StructLayoutAttribute(
        System::Runtime::InteropServices::LayoutKind::Sequential, Pack = 1)]
    public value struct Pointer
    {
        UInt64 Address;
        UInt64 PointerValue;
        Pointer(UInt64 address, UInt64 pointerValue) : Address(address), PointerValue(pointerValue) {}
    };

    public ref class PointerPath
    {
    public:
        List<UInt64>^ pointerPath = gcnew List<UInt64>();
        void AddRange(List<UInt64>^ list) { pointerPath->AddRange(list); }
        void Add(UInt64 pointer) { pointerPath->Add(pointer); }
        property UInt64 default[int] { UInt64 get(int i) { return pointerPath[i]; } }
        property int Count { int get() { return pointerPath->Count; } }
    };

    public ref class PointerList
    {
    public:
        delegate void NewPathGeneratedHandler(PointerList^ pointerList,
            List<long long>^ pathOffset, List<Pointer>^ pathAddress);
        NewPathGeneratedHandler^ NewPathGeneratedEvent;

        property bool Stop;
        property int Count { int get() { return byAddress->Count; } }

        void Add(Pointer pointer) { byAddress->Add(pointer); byValue->Add(pointer); }
        void Clear()
        {
            byAddress->Clear();
            byValue->Clear();
            generatedPaths = 0;
            Stop = false;
        }
        UInt64 GetTailAddress(PointerResult^ result, MappedSectionList^ sections);
        void Save();
        void Load();
        void Init();
        void FindPointerList(UInt64 address, List<int>^ range)
        {
            generatedPaths = 0;
            FindPaths(gcnew List<long long>(), gcnew List<Pointer>(), address, range, 0);
        }

    private:
        List<Pointer>^ byAddress = gcnew List<Pointer>();
        List<Pointer>^ byValue = gcnew List<Pointer>();
        int generatedPaths = 0;
        literal int MAX_GENERATED_PATHS = 25000;

        ref class ComparerByAddress : IComparer<Pointer>
        {
        public:
            virtual int Compare(Pointer x, Pointer y) { return x.Address.CompareTo(y.Address); }
        };

        ref class ComparerByPointerValue : IComparer<Pointer>
        {
        public:
            virtual int Compare(Pointer x, Pointer y)
            {
                int result = x.PointerValue.CompareTo(y.PointerValue);
                return result != 0 ? result : x.Address.CompareTo(y.Address);
            }
        };

        static int BinarySearchByAddressExact(List<Pointer>^ list, UInt64 address);
        static int BinarySearchByAddressFloor(List<Pointer>^ list, UInt64 address);
        static int BinarySearchByValue(List<Pointer>^ list, UInt64 value);
        List<Pointer>^ GetPointerListByValue(UInt64 value);
        int GetPointerByAddress(UInt64 address, Pointer% pointer);
        void FindPaths(List<long long>^ pathOffset, List<Pointer>^ pathAddress,
            UInt64 address, List<int>^ range, int level);
    };
}
