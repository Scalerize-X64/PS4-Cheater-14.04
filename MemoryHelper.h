#pragma once
#include "Util.h"
#include "NumberText.h"
#include "ProcessManager.h"

namespace PS4_Cheater
{
    using namespace System;
    using namespace System::Threading;
    using namespace System::Globalization;
    using namespace libdebug;

    public enum class CompareType
    {
        EXACT_VALUE, FUZZY_VALUE, INCREASED_VALUE, INCREASED_VALUE_BY,
        DECREASED_VALUE, DECREASED_VALUE_BY, BIGGER_THAN_VALUE, SMALLER_THAN_VALUE,
        CHANGED_VALUE, UNCHANGED_VALUE, BETWEEN_VALUE, UNKNOWN_INITIAL_VALUE,
        POINTER_VALUE, NONE
    };

    // Was "ValueType" in C#; renamed to avoid clashing with System::ValueType
    public enum class ScanValueType
    {
        BYTE_TYPE, USHORT_TYPE, UINT_TYPE, ULONG_TYPE,
        SBYTE_TYPE, SHORT_TYPE, INT_TYPE, LONG_TYPE, FLOAT_TYPE,
        DOUBLE_TYPE, STRING_TYPE, HEX_TYPE, POINTER_TYPE, NONE_TYPE
    };

    public ref class MemoryHelper
    {
    public:
        static int num_threads = 3;
        static array<PS4DBG^>^ ps4 = gcnew array<PS4DBG^>(num_threads);

        delegate String^ BytesToStringHandler(array<Byte>^ value);
        delegate array<Byte>^ StringToBytesHandler(String^ value);
        delegate bool ComparatorHandler(array<Byte>^ value0, array<Byte>^ value1,
            array<Byte>^ oldValue, array<Byte>^ newValue);

        property BytesToStringHandler^ BytesToString;
        property BytesToStringHandler^ BytesToHexString;
        property StringToBytesHandler^ StringToBytes;
        property StringToBytesHandler^ HexStringToBytes;
        property ComparatorHandler^ Comparer;

        property int Length;
        property int Alignment;
        property ScanValueType ValueType;
        property PS4_Cheater::CompareType CompareType;
        property bool ParseFirstValue;
        property bool ParseSecondValue;

        MemoryHelper(bool defaultProcessID, int processID)
        {
            selfProcessID = processID;
            useDefaultProcessID = defaultProcessID;
            sessionGeneration = GetConnectionGeneration();
        }

        static bool Connect(String^ ip);
        static bool Disconnect();
        static bool IsConnected();
        static int GetConnectionGeneration();
        static ProcessList^ GetProcessList();
        static Nullable<ProcessInfo> GetProcessInfo(int processID);
        static ProcessMap^ GetProcessMaps(int processID);

        // Pausing needs a debugger attached to the game; Resume detaches it again
        delegate void InterruptHandler(UInt32 lwpid, regs r, dbregs d);
        static event InterruptHandler^ Interrupted;
        static bool KeepAttached;   // set while the disassembler has breakpoints
        static bool Paused;         // set between Pause and Resume
        static PS4DBG^ LockDebugger(int processID);
        static void UnlockDebugger();
        static UInt64 Allocate(int processID, int length);
        static void OnInterrupt(UInt32 lwpid, UInt32 status, String^ tdname, regs r, fpregs f, dbregs d)
        { Interrupted(lwpid, r, d); }
        static void Pause(int processID);
        static void Resume(int processID);
        static void Kill(int processID);
        static void Detach();

        array<Byte>^ ReadMemory(UInt64 address, int length) { return ReadMemory(address, length, 0); }
        array<Byte>^ ReadMemory(UInt64 address, int length, int threadId);
        void WriteMemory(UInt64 address, array<Byte>^ data);
        array<Byte>^ GetBytesByType(UInt64 address) { return ReadMemory(address, Length); }
        void SetBytesByType(UInt64 address, array<Byte>^ data) { WriteMemory(address, data); }

        static array<Byte>^ string_to_hex_bytes(String^ hex);

        void CompareWithMemoryBufferNewScanner(array<Byte>^ value0, array<Byte>^ value1,
            array<Byte>^ buffer, ResultList^ newList, UInt32 baseAddress, int validLength);
        void CompareWithMemoryBufferPointerScanner(MappedSectionList^ sections,
            array<Byte>^ buffer, PointerList^ pointerList, UInt64 baseAddress, int validLength);

        static ScanValueType GetValueTypeByString(String^ valueType);
        static String^ GetStringOfValueType(ScanValueType valueType);
        static PS4_Cheater::CompareType GetCompareByString(String^ compareType);

        void InitMemoryHandler(String^ valueType, String^ compareType, bool aligned)
        { InitMemoryHandler(valueType, compareType, aligned, 0); }
        void InitMemoryHandler(String^ valueType, String^ compareType, bool aligned, int typeLength);
        void InitMemoryHandler(ScanValueType valueType, PS4_Cheater::CompareType compareType, bool aligned)
        { InitMemoryHandler(valueType, compareType, aligned, 0); }
        void InitMemoryHandler(ScanValueType valueType, PS4_Cheater::CompareType compareType,
            bool aligned, int typeLength);

        void InitNextScanMemoryHandler(String^ compareType)
        { InitNextScanMemoryHandler(GetCompareByString(compareType)); }
        void InitNextScanMemoryHandler(PS4_Cheater::CompareType compareType);

    private:
        static array<Mutex^>^ mutex;
        static MemoryHelper()
        {
            mutex = gcnew array<Mutex^>(num_threads);
            for (int i = 0; i < num_threads; i++)
                mutex[i] = gcnew Mutex();
        }

        int selfProcessID;
        int sessionGeneration;
        bool useDefaultProcessID;
        property int ProcessID
        {
            int get() { return useDefaultProcessID ? Util::DefaultProcessID : selfProcessID; }
        }

        // One template per comparison replaces the per-type C# methods
        template<typename T> static T Read(array<Byte>^ b)
        {
            if (b->Length < (int)sizeof(T)) throw gcnew ArgumentException("Length!!!");
            pin_ptr<Byte> p = &b[0];
            return *reinterpret_cast<T*>(p);
        }
        // Floating point values are matched with a tolerance, integers exactly
        template<typename A, typename B> static bool Near(A a, B b) { return a == b; }
        static bool Near(float a, float b) { return Math::Abs(a - b) < 0.0001; }
        static bool Near(double a, double b) { return Math::Abs(a - b) < 0.0001; }

#define CMP(name) template<typename T> bool name(array<Byte>^ v0, array<Byte>^ v1, array<Byte>^ o, array<Byte>^ n)
        CMP(Any)         { return Read<T>(n) != 0; }
        CMP(Fuzzy)       { return Math::Abs(Read<T>(v0) - Read<T>(n)) < 1; }
        CMP(Exact)       { return Near(Read<T>(v0), Read<T>(n)); }
        CMP(Changed)     { return !Near(Read<T>(o), Read<T>(n)); }
        CMP(Unchanged)   { return Near(Read<T>(o), Read<T>(n)); }
        CMP(Increased)   { return Read<T>(n) > Read<T>(o); }
        CMP(IncreasedBy) { return Near(Read<T>(n), Read<T>(o) + Read<T>(v0)); }
        CMP(Decreased)   { return Read<T>(n) < Read<T>(o); }
        CMP(DecreasedBy) { return Near(Read<T>(n), Read<T>(o) - Read<T>(v0)); }
        CMP(Bigger)      { return Read<T>(n) > Read<T>(v0); }
        CMP(Smaller)     { return Read<T>(n) < Read<T>(v0); }
        CMP(Between)     { return Read<T>(n) <= Read<T>(v1) && Read<T>(n) >= Read<T>(v0); }
#undef CMP

        // Exact Value on numbers, read straight from the buffer: no copy and no delegate
        // call for an offset that does not match. Matching is the same Near() as Exact().
        template<typename T> void ScanExact(array<Byte>^ value0, array<Byte>^ buffer,
            ResultList^ list, UInt32 baseAddress, int validLength, int alignment)
        {
            const int size = (int)sizeof(T);
            const T target = Read<T>(value0);
            int end = Math::Min(validLength, buffer->Length - size + 1);
            if (end <= 0) return;
            array<Byte>^ match = gcnew array<Byte>(size);
            pin_ptr<Byte> pinned = &buffer[0];
            const Byte* data = pinned;
            for (int i = 0; i < end; i += alignment)
                if (Near(target, *reinterpret_cast<const T*>(data + i)))
                {
                    Buffer::BlockCopy(buffer, i, match, 0, size);
                    list->Add((UInt32)i + baseAddress, match);
                }
        }

        bool EqualBytes(array<Byte>^ v0, array<Byte>^ v1, array<Byte>^ o, array<Byte>^ n);

        template<typename T> void SelectComparer(PS4_Cheater::CompareType type)
        {
#define USE(name) Comparer = gcnew ComparatorHandler(this, &MemoryHelper::name<T>); break
            switch (type)
            {
            case PS4_Cheater::CompareType::UNKNOWN_INITIAL_VALUE: USE(Any);
            case PS4_Cheater::CompareType::EXACT_VALUE: USE(Exact);
            case PS4_Cheater::CompareType::CHANGED_VALUE: USE(Changed);
            case PS4_Cheater::CompareType::UNCHANGED_VALUE: USE(Unchanged);
            case PS4_Cheater::CompareType::INCREASED_VALUE: USE(Increased);
            case PS4_Cheater::CompareType::INCREASED_VALUE_BY: USE(IncreasedBy);
            case PS4_Cheater::CompareType::DECREASED_VALUE: USE(Decreased);
            case PS4_Cheater::CompareType::DECREASED_VALUE_BY: USE(DecreasedBy);
            case PS4_Cheater::CompareType::BIGGER_THAN_VALUE: USE(Bigger);
            case PS4_Cheater::CompareType::SMALLER_THAN_VALUE: USE(Smaller);
            case PS4_Cheater::CompareType::BETWEEN_VALUE: USE(Between);
            }
#undef USE
        }
    };
}
