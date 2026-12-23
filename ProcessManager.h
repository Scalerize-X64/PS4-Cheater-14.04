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

        int bit_count(UInt64 data, int end);
        int bit_position(UInt64 data, int pos);

    public:
        ResultList(int elementSize, int elementAlignment);
        void Add(UInt32 memoryAddressOffset, array<Byte>^ memoryValue);
        void Clear();
        void Get(UInt32% memoryAddressOffset, array<Byte>^% memoryValue);
        void Set(array<Byte>^ memoryValue);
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
