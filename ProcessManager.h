#pragma once

namespace PS4_Cheater
{
    using namespace System;
    using namespace System::Collections::Generic;

    ref class MemoryHelper;
    ref class PointerList;
    ref class ProcessManager;
    ref class MappedSectionList;

    public ref class ResultList
    {
    private:
        literal int buffer_size = 4096 * 16;
        literal int OFFSET_SIZE = 4;
        literal int BIT_MAP_SIZE = 8;

        List<array<Byte>^>^ buffer_list;
        int buffer_tag_offset, buffer_tag_elem_count, buffer_id;
        int count, iterator, element_size, element_alignment;

        // Every 64th block, so any result can be reached without walking the whole list
        literal int mark_every = 64;
        List<int>^ mark_first; List<int>^ mark_page; List<int>^ mark_offset;

        int bit_count(UInt64 data, int end);
        int bit_position(UInt64 data, int pos);

    public:
        ResultList(int elementSize, int elementAlignment);
        void Add(UInt32 memoryAddressOffset, array<Byte>^ memoryValue);
        void Clear();
        void Get(UInt32% memoryAddressOffset, array<Byte>^% memoryValue);
        void Set(array<Byte>^ memoryValue);
        void BuildIndex();
        // Takes over the results of a list covering higher addresses. Add() must not follow.
        void Append(ResultList^ other);
        // Reads result number index without touching the Begin/Next iterator
        void GetAt(int index, UInt32% memoryAddressOffset, array<Byte>^% memoryValue);
        void Begin();
        void Next();
        bool End() { return iterator >= count; }
        property int Count { int get() { return count; } }
    };

    public ref class MappedSection
    {
    public:
        property UInt64 Start;
        property int Length;
        property String^ Name;
        property bool Check;
        property UInt32 Prot;
        property PS4_Cheater::ResultList^ ResultList;

        void UpdateResultList(ProcessManager^ processManager, MemoryHelper^ memoryHelper,
            String^ value0, String^ value1, bool isHex, bool newScan, int threadId,
            System::ComponentModel::BackgroundWorker^ worker);
        void PointerSearchInit(MappedSectionList^ sections, MemoryHelper^ memoryHelper,
            PointerList^ pointerList);

    private:
        void RescanResults(MemoryHelper^ memoryHelper, array<Byte>^ value0, array<Byte>^ value1,
            PS4_Cheater::ResultList^ newList, int threadId, System::ComponentModel::BackgroundWorker^ worker);
    };

    public ref class MappedSectionList
    {
    private:
        List<MappedSection^>^ sections = gcnew List<MappedSection^>();
        int FindSectionID(UInt64 address);

    public:
        property UInt64 TotalMemorySize;
        property MappedSection^ default[int]
        {
            MappedSection^ get(int index) { return sections[index]; }
        }
        property int Count { int get() { return sections->Count; } }

        int GetMappedSectionID(UInt64 address);
        MappedSection^ GetMappedSection(UInt64 address);
        void SectionCheck(int idx, bool isChecked);
        String^ GetSectionName(int idx);
        List<MappedSection^>^ GetMappedSectionList(String^ name, int prot);
        void InitMemorySectionList(libdebug::ProcessMap^ pm);
        UInt64 TotalResultCount();
        void ClearResultList();
        void Clear();
        MappedSectionList^ CloneSnapshot();
    };

    // One block of memory on its way from a reader thread to a compare thread
    ref class ScanPiece
    {
    public:
        MappedSection^ Section; Object^ Job;
        UInt32 Start; int Valid, Length;   // bytes where a match may begin, and bytes to read
        array<Byte>^ Buffer;
        ResultList^ Found;                 // first scan
        // Next scan: the earlier results inside this block, and which of them still match
        List<UInt32>^ Offsets; List<array<Byte>^>^ Old; List<int>^ Matches;
        int Order;
    };

    // Next scan of one section. Blocks may finish in any order but are stored in order.
    ref class RescanJob
    {
    public:
        MappedSection^ Section; ResultList^ Source; ResultList^ Target;
        int Taken, Stored; bool Empty;
        Dictionary<int, ScanPiece^>^ Waiting = gcnew Dictionary<int, ScanPiece^>();
    };

    // "Fast scan": threads take blocks from a shared queue, and reading goes on while
    // other threads compare. The results are the same as the normal scan gives.
    ref class FastScanner
    {
    public:
        FastScanner(MappedSectionList^ sections, MemoryHelper^ memoryHelper, String^ value0, String^ value1,
            bool isHex, bool newScan, System::ComponentModel::BackgroundWorker^ worker);
        void Start();
        bool Wait(int milliseconds);
        void Finish();   // reports any error, then hands the results to the sections
        property double Progress { double get(); }

    private:
        literal int PIECE = 16 * 1024 * 1024;
        MappedSectionList^ sections; MemoryHelper^ memory;
        array<Byte>^ first; array<Byte>^ second; bool newScan;
        System::ComponentModel::BackgroundWorker^ worker;
        List<ScanPiece^>^ pieces = gcnew List<ScanPiece^>();
        List<RescanJob^>^ jobs = gcnew List<RescanJob^>();
        System::Collections::Concurrent::BlockingCollection<ScanPiece^>^ queue;
        System::Threading::CancellationTokenSource^ stop = gcnew System::Threading::CancellationTokenSource();
        array<System::Threading::Tasks::Task^>^ tasks;
        Exception^ error;
        int nextPiece, nextJob, readers;
        long long done, total;

        bool Stopping() { return worker->CancellationPending || stop->IsCancellationRequested; }
        void Fail(Exception^ e);
        void ReadLoop(Object^ thread);
        void ReadPieces(int thread);
        void ReadResults(int thread);
        ScanPiece^ TakeResults(RescanJob^ job);
        void CompareLoop();
        void Compare(ScanPiece^ piece);
        void Store(ScanPiece^ piece);
    };

    public ref class ProcessManager
    {
    private:
        PS4_Cheater::MappedSectionList^ sectionList = gcnew PS4_Cheater::MappedSectionList();

    public:
        property PS4_Cheater::MappedSectionList^ MappedSectionList
        {
            PS4_Cheater::MappedSectionList^ get() { return sectionList; }
        }

        Nullable<libdebug::ProcessInfo> GetProcessInfo(String^ processName);
        String^ GetProcessName(int idx);
    };
}
