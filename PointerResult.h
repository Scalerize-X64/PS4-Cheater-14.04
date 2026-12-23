#pragma once
#include "ProcessManager.h"

namespace PS4_Cheater
{
    using namespace System;
    using namespace System::Collections::Generic;

    // Moved out of PointerFinder.cs so PointerList doesn't depend on the form
    public ref class PointerResult
    {
    public:
        property int BaseSectionID;
        property UInt64 BaseOffset;
        property array<long long>^ Offsets;

        PointerResult(int baseSectionID, UInt64 baseOffset, List<long long>^ offsets)
        {
            BaseSectionID = baseSectionID;
            BaseOffset = baseOffset;
            Offsets = offsets->ToArray();
            Array::Reverse(Offsets);
        }

        UInt64 GetBaseAddress(MappedSectionList^ sections)
        {
            if (sections == nullptr || BaseSectionID < 0 || BaseSectionID >= sections->Count)
                return 0;
            return sections[BaseSectionID]->Start + BaseOffset;
        }
    };
}
