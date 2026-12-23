#include "MemoryHelper.h"
#include "PointerList.h"

using namespace System;
using namespace System::Globalization;
using namespace System::Reflection;
using namespace System::Net::Sockets;
using namespace System::IO;
using namespace libdebug;

namespace PS4_Cheater
{
    static int attachedProcess = -1;
    static int connectionGeneration = 0;

    int MemoryHelper::GetConnectionGeneration()
    {
        return connectionGeneration;
    }

    // libdebug keeps its socket private. Its Disconnect() sends a final command before
    // its own try/catch, so a stale connection can throw before the socket is closed.
    // Use the public API first, then close the underlying socket as a defensive fallback.
    static void ForceCloseClientSocket(PS4DBG^ client)
    {
        if (client == nullptr) return;
        try
        {
            FieldInfo^ socketField = client->GetType()->GetField("sock",
                BindingFlags::Instance | BindingFlags::NonPublic);
            if (socketField == nullptr) return;
            Socket^ socket = dynamic_cast<Socket^>(socketField->GetValue(client));
            if (socket != nullptr)
            {
                try { socket->Shutdown(SocketShutdown::Both); } catch (Exception^) {}
                try { socket->Close(); } catch (Exception^) {}
            }
        }
        catch (Exception^) {}
    }

    // Conversions used only through the delegates
    ref class Convert_ abstract sealed
    {
    public:
        static String^ Hex(array<Byte>^ v) { return NumberText::Bytes(v); }
        static String^ Text(array<Byte>^ v) { return System::Text::Encoding::Default->GetString(v); }

        static String^ Double_(array<Byte>^ v) { return BitConverter::ToDouble(v, 0).ToString("R", CultureInfo::InvariantCulture); }
        static String^ Float(array<Byte>^ v) { return BitConverter::ToSingle(v, 0).ToString("R", CultureInfo::InvariantCulture); }
        static String^ U64(array<Byte>^ v) { return BitConverter::ToUInt64(v, 0).ToString(); }
        static String^ U32(array<Byte>^ v) { return BitConverter::ToUInt32(v, 0).ToString(); }
        static String^ U16(array<Byte>^ v) { return BitConverter::ToUInt16(v, 0).ToString(); }
        static String^ U8(array<Byte>^ v) { return v[0].ToString(); }
        static String^ I64(array<Byte>^ v) { return BitConverter::ToInt64(v, 0).ToString(); }
        static String^ I32(array<Byte>^ v) { return BitConverter::ToInt32(v, 0).ToString(); }
        static String^ I16(array<Byte>^ v) { return BitConverter::ToInt16(v, 0).ToString(); }
        static String^ I8(array<Byte>^ v) { return ((SByte)v[0]).ToString(); }

        static String^ Hex64(array<Byte>^ v) { return "0x" + BitConverter::ToUInt64(v, 0).ToString("X16"); }
        static String^ Hex32(array<Byte>^ v) { return "0x" + BitConverter::ToUInt32(v, 0).ToString("X8"); }
        static String^ Hex16(array<Byte>^ v) { return "0x" + BitConverter::ToUInt16(v, 0).ToString("X4"); }
        static String^ Hex8(array<Byte>^ v) { return "0x" + v[0].ToString("X2"); }
        static String^ IHex64(array<Byte>^ v) { return NumberText::Signed(BitConverter::ToInt64(v, 0), "X16"); }
        static String^ IHex32(array<Byte>^ v) { return NumberText::Signed(BitConverter::ToInt32(v, 0), "X8"); }
        static String^ IHex16(array<Byte>^ v) { return NumberText::Signed(BitConverter::ToInt16(v, 0), "X4"); }
        static String^ IHex8(array<Byte>^ v) { return NumberText::Signed((SByte)v[0], "X2"); }

        // "false": decimal unless the text starts with 0x. "true": hex with or without 0x.
        static array<Byte>^ ToDouble(String^ s) { return NumberText::ParseDouble(s, false); }
        static array<Byte>^ ToFloat(String^ s) { return NumberText::ParseSingle(s, false); }
        static array<Byte>^ To64(String^ s) { return BitConverter::GetBytes(NumberText::ParseUnsigned(s, false, UInt64::MaxValue)); }
        static array<Byte>^ To32(String^ s) { return BitConverter::GetBytes((UInt32)NumberText::ParseUnsigned(s, false, UInt32::MaxValue)); }
        static array<Byte>^ To16(String^ s) { return BitConverter::GetBytes((UInt16)NumberText::ParseUnsigned(s, false, UInt16::MaxValue)); }
        // An 8-bit value must serialize to exactly one byte.
        static array<Byte>^ To8(String^ s) { return gcnew array<Byte>{ (Byte)NumberText::ParseUnsigned(s, false, Byte::MaxValue) }; }
        static array<Byte>^ ToI64(String^ s) { return BitConverter::GetBytes(NumberText::ParseSigned(s, false, 64)); }
        static array<Byte>^ ToI32(String^ s) { return BitConverter::GetBytes((Int32)NumberText::ParseSigned(s, false, 32)); }
        static array<Byte>^ ToI16(String^ s) { return BitConverter::GetBytes((Int16)NumberText::ParseSigned(s, false, 16)); }
        static array<Byte>^ ToI8(String^ s) { return gcnew array<Byte>{ (Byte)NumberText::ParseSigned(s, false, 8) }; }
        static array<Byte>^ ToText(String^ s) { return System::Text::Encoding::Default->GetBytes(s); }

        static array<Byte>^ HexToDouble(String^ s) { return NumberText::ParseDouble(s, true); }
        static array<Byte>^ HexToFloat(String^ s) { return NumberText::ParseSingle(s, true); }
        static array<Byte>^ HexTo64(String^ s) { return BitConverter::GetBytes(NumberText::ParseUnsigned(s, true, UInt64::MaxValue)); }
        static array<Byte>^ HexTo32(String^ s) { return BitConverter::GetBytes((UInt32)NumberText::ParseUnsigned(s, true, UInt32::MaxValue)); }
        static array<Byte>^ HexTo16(String^ s) { return BitConverter::GetBytes((UInt16)NumberText::ParseUnsigned(s, true, UInt16::MaxValue)); }
        static array<Byte>^ HexTo8(String^ s) { return gcnew array<Byte>{ (Byte)NumberText::ParseUnsigned(s, true, Byte::MaxValue) }; }
        static array<Byte>^ HexToI64(String^ s) { return BitConverter::GetBytes(NumberText::ParseSigned(s, true, 64)); }
        static array<Byte>^ HexToI32(String^ s) { return BitConverter::GetBytes((Int32)NumberText::ParseSigned(s, true, 32)); }
        static array<Byte>^ HexToI16(String^ s) { return BitConverter::GetBytes((Int16)NumberText::ParseSigned(s, true, 16)); }
        static array<Byte>^ HexToI8(String^ s) { return gcnew array<Byte>{ (Byte)NumberText::ParseSigned(s, true, 8) }; }
    };

    array<Byte>^ MemoryHelper::string_to_hex_bytes(String^ hex)
    {
        return NumberText::ParseBytes(hex);
    }

    bool MemoryHelper::IsConnected()
    {
        bool connected = true;
        for (int i = 0; i < num_threads; ++i)
        {
            mutex[i]->WaitOne();
            try
            {
                if (ps4[i] == nullptr || !ps4[i]->IsConnected)
                    connected = false;
            }
            finally { mutex[i]->ReleaseMutex(); }
            if (!connected) break;
        }
        return connected;
    }

    bool MemoryHelper::Connect(String^ ip)
    {
        // Do not retain handles from an earlier address or partially failed attempt.
        Disconnect();
        if (String::IsNullOrWhiteSpace(ip)) return false;

        for (int i = 0; i < num_threads; ++i)
        {
            bool connected = false;
            PS4DBG^ client = nullptr;
            mutex[i]->WaitOne();
            try
            {
                client = gcnew PS4DBG(ip);
                // Retain even a failed client so its newly-created socket is closed below.
                ps4[i] = client;
                client->Connect();
                connected = client->IsConnected;
            }
            catch (Exception^)
            {
                ps4[i] = client;
                connected = false;
            }
            finally { mutex[i]->ReleaseMutex(); }

            if (!connected)
            {
                Disconnect();
                return false;
            }
        }
        bool connected = IsConnected();
        if (connected)
            ++connectionGeneration;
        else
            Disconnect();
        return connected;
    }

    bool MemoryHelper::Disconnect()
    {
        bool success = true;
        for (int i = 0; i < num_threads; ++i)
        {
            mutex[i]->WaitOne();
            try
            {
                PS4DBG^ client = ps4[i];
                if (client != nullptr)
                {
                    // The debugger is attached only through channel zero.
                    if (i == 0 && client->IsConnected && client->IsDebugging)
                    {
                        try { client->DetachDebugger(); }
                        catch (Exception^) { success = false; }
                    }

                    // libdebug's Disconnect sends CONSOLE_END before its internal try block.
                    // Check IsConnected first and catch failures so one dead socket does not
                    // prevent the remaining channels from being released.
                    if (client->IsConnected)
                    {
                        try
                        {
                            client->Disconnect();
                            if (client->IsConnected) success = false;
                        }
                        catch (Exception^) { success = false; }
                    }
                    // Also close clients whose Connect() failed, or whose peer vanished
                    // before libdebug could complete its public Disconnect() call.
                    ForceCloseClientSocket(client);
                    ps4[i] = nullptr;
                }
            }
            finally { mutex[i]->ReleaseMutex(); }
        }
        attachedProcess = -1;
        ++connectionGeneration; // invalidate helpers tied to the old console session
        return success;
    }

    array<Byte>^ MemoryHelper::ReadMemory(UInt64 address, int length, int threadId)
    {
        if (length < 0) throw gcnew ArgumentOutOfRangeException("length");
        if (threadId < 0 || threadId >= num_threads)
            throw gcnew ArgumentOutOfRangeException("threadId");

        if (!useDefaultProcessID && sessionGeneration != GetConnectionGeneration())
            throw gcnew InvalidOperationException("The PS4 connection changed. Reopen this window for the current session.");
        int targetProcessID = ProcessID;
        if (targetProcessID <= 0)
            throw gcnew InvalidOperationException("Select a process before reading memory.");

        mutex[threadId]->WaitOne();
        try
        {
            PS4DBG^ client = ps4[threadId];
            if (client == nullptr || !client->IsConnected)
                throw gcnew InvalidOperationException("Not connected to the PS4.");
            array<Byte>^ data = client->ReadMemory(targetProcessID, address, length);
            if (data == nullptr || data->Length != length)
                throw gcnew IOException("The PS4 returned an incomplete memory read.");
            return data;
        }
        finally { mutex[threadId]->ReleaseMutex(); }
    }

    void MemoryHelper::WriteMemory(UInt64 address, array<Byte>^ data)
    {
        if (data == nullptr) throw gcnew ArgumentNullException("data");
        if (!useDefaultProcessID && sessionGeneration != GetConnectionGeneration())
            throw gcnew InvalidOperationException("The PS4 connection changed. Reopen this window for the current session.");
        int targetProcessID = ProcessID;
        if (targetProcessID <= 0)
            throw gcnew InvalidOperationException("Select a process before writing memory.");
        mutex[0]->WaitOne();
        try
        {
            PS4DBG^ client = ps4[0];
            if (client == nullptr || !client->IsConnected)
                throw gcnew InvalidOperationException("Not connected to the PS4.");
            client->WriteMemory(targetProcessID, address, data);
        }
        finally { mutex[0]->ReleaseMutex(); }
    }

    ProcessList^ MemoryHelper::GetProcessList()
    {
        mutex[0]->WaitOne();
        try
        {
            if (ps4[0] == nullptr || !ps4[0]->IsConnected) return nullptr;
            return ps4[0]->GetProcessList();
        }
        catch (Exception^) { return nullptr; }
        finally { mutex[0]->ReleaseMutex(); }
    }

    Nullable<ProcessInfo> MemoryHelper::GetProcessInfo(int processID)
    {
        mutex[0]->WaitOne();
        try
        {
            if (ps4[0] == nullptr || !ps4[0]->IsConnected) return Nullable<ProcessInfo>();
            return Nullable<ProcessInfo>(ps4[0]->GetProcessInfo(processID));
        }
        catch (Exception^) { return Nullable<ProcessInfo>(); }
        finally { mutex[0]->ReleaseMutex(); }
    }

    ProcessMap^ MemoryHelper::GetProcessMaps(int processID)
    {
        mutex[0]->WaitOne();
        try
        {
            if (ps4[0] == nullptr || !ps4[0]->IsConnected) return nullptr;
            return ps4[0]->GetProcessMaps(processID);
        }
        catch (Exception^) { return nullptr; }
        finally { mutex[0]->ReleaseMutex(); }
    }

    static void AttachTo(int processID)
    {
        PS4DBG^ ps4 = MemoryHelper::ps4[0];
        if (ps4 == nullptr || !ps4->IsConnected)
            throw gcnew InvalidOperationException("Not connected to the PS4.");
        if (ps4->IsDebugging && attachedProcess != processID)
        {
            ps4->DetachDebugger();
            attachedProcess = -1;
        }
        if (!ps4->IsDebugging)
        {
            ps4->AttachDebugger(processID, gcnew PS4DBG::DebuggerInterruptCallback(&MemoryHelper::OnInterrupt));
            attachedProcess = processID;
            MemoryHelper::Paused = false;   // a fresh attach is running
        }
    }

    PS4DBG^ MemoryHelper::LockDebugger(int processID)
    {
        mutex[0]->WaitOne();
        try { AttachTo(processID); }
        catch (Exception^) { mutex[0]->ReleaseMutex(); throw; }
        return ps4[0];
    }

    void MemoryHelper::UnlockDebugger() { mutex[0]->ReleaseMutex(); }

    UInt64 MemoryHelper::Allocate(int processID, int length)
    {
        mutex[0]->WaitOne();
        try { return ps4[0]->AllocateMemory(processID, length); }
        finally { mutex[0]->ReleaseMutex(); }
    }

    void MemoryHelper::Pause(int processID)
    {
        mutex[0]->WaitOne();
        try { AttachTo(processID); ps4[0]->ProcessStop(); Paused = true; }
        finally { mutex[0]->ReleaseMutex(); }
    }

    void MemoryHelper::Resume(int processID)
    {
        mutex[0]->WaitOne();
        try
        {
            if (ps4[0] == nullptr || !ps4[0]->IsConnected)
                throw gcnew InvalidOperationException("Not connected to the PS4.");
            if (!ps4[0]->IsDebugging) return;   // nothing is paused
            ps4[0]->ProcessResume();
            Paused = false;
            if (KeepAttached) return;   // detaching would drop breakpoints
            ps4[0]->DetachDebugger();
            attachedProcess = -1;
        }
        finally { mutex[0]->ReleaseMutex(); }
    }

    void MemoryHelper::Kill(int processID)
    {
        mutex[0]->WaitOne();
        try
        {
            AttachTo(processID);
            ps4[0]->ProcessKill();
            try { ps4[0]->DetachDebugger(); } catch (Exception^) {}
            attachedProcess = -1;
        }
        finally { mutex[0]->ReleaseMutex(); }
    }

    void MemoryHelper::Detach()
    {
        mutex[0]->WaitOne();
        try
        {
            if (ps4[0] != nullptr && ps4[0]->IsConnected && ps4[0]->IsDebugging)
            ps4[0]->DetachDebugger();
            attachedProcess = -1;
        }
        catch (Exception^) {}
        finally { mutex[0]->ReleaseMutex(); }
    }

    void MemoryHelper::CompareWithMemoryBufferNewScanner(array<Byte>^ value0, array<Byte>^ value1,
        array<Byte>^ buffer, ResultList^ newList, UInt32 baseAddress, int validLength)
    {
        if (buffer == nullptr || newList == nullptr)
            throw gcnew ArgumentNullException("buffer");
        int length = Length;
        if (length <= 0)
            throw gcnew InvalidOperationException("The scan value must contain at least one byte.");
        int alignment = Alignment;
        if (alignment <= 0) throw gcnew InvalidOperationException("Invalid scan alignment.");
        if (CompareType == PS4_Cheater::CompareType::EXACT_VALUE)
        {
#define EXACT(kind, T) case ScanValueType::kind: \
            ScanExact<T>(value0, buffer, newList, baseAddress, validLength, alignment); return
            switch (ValueType)
            {
            EXACT(BYTE_TYPE, Byte); EXACT(SBYTE_TYPE, SByte);
            EXACT(USHORT_TYPE, UInt16); EXACT(SHORT_TYPE, Int16);
            EXACT(UINT_TYPE, UInt32); EXACT(INT_TYPE, Int32);
            EXACT(ULONG_TYPE, UInt64); EXACT(LONG_TYPE, Int64);
            EXACT(FLOAT_TYPE, float); EXACT(DOUBLE_TYPE, double);
            }   // String and Hex take the general loop below
#undef EXACT
        }

        array<Byte>^ newValue = gcnew array<Byte>(length);
        array<Byte>^ dummy = gcnew array<Byte>(length);
        for (int i = 0; i < validLength && i + length <= buffer->Length; i += alignment)
        {
            Buffer::BlockCopy(buffer, i, newValue, 0, length);
            if (Comparer(value0, value1, dummy, newValue))
                newList->Add((UInt32)i + baseAddress, newValue);
        }
    }

    void MemoryHelper::CompareWithMemoryBufferPointerScanner(MappedSectionList^ sections,
        array<Byte>^ buffer, PointerList^ pointerList, UInt64 baseAddress, int validLength)
    {
        if (buffer == nullptr || pointerList == nullptr || sections == nullptr) return;
        if (validLength < 0 || validLength > buffer->Length)
            throw gcnew ArgumentOutOfRangeException("validLength");
        // Only emit pointers whose first byte belongs to this chunk. The caller
        // supplies up to seven look-ahead bytes so pointers crossing chunk edges
        // are not lost and are not emitted twice.
        for (int i = 0; i < validLength && i + 8 <= buffer->Length; i += 8)
        {
            UInt64 address = BitConverter::ToUInt64(buffer, i);
            if (sections->GetMappedSectionID(address) != -1)
                pointerList->Add(Pointer(baseAddress + (UInt64)i, address));
        }
    }

    bool MemoryHelper::EqualBytes(array<Byte>^ v0, array<Byte>^, array<Byte>^, array<Byte>^ n)
    {
        if (v0->Length != n->Length)
            throw gcnew ArgumentException("Length!!!");
        for (int i = 0; i < v0->Length; ++i)
            if (v0[i] != n[i]) return false;
        return true;
    }

    ScanValueType MemoryHelper::GetValueTypeByString(String^ s)
    {
        if (String::Equals(s, CONSTANT::BYTE_8_TYPE, StringComparison::OrdinalIgnoreCase)) return ScanValueType::ULONG_TYPE;
        if (String::Equals(s, CONSTANT::BYTE_4_TYPE, StringComparison::OrdinalIgnoreCase)) return ScanValueType::UINT_TYPE;
        if (String::Equals(s, CONSTANT::BYTE_2_TYPE, StringComparison::OrdinalIgnoreCase)) return ScanValueType::USHORT_TYPE;
        if (String::Equals(s, CONSTANT::BYTE_TYPE, StringComparison::OrdinalIgnoreCase) || String::Equals(s, CONSTANT::BYTE_1_TYPE, StringComparison::OrdinalIgnoreCase)) return ScanValueType::BYTE_TYPE;
        if (String::Equals(s, CONSTANT::SBYTE_TYPE, StringComparison::OrdinalIgnoreCase)) return ScanValueType::SBYTE_TYPE;
        if (String::Equals(s, CONSTANT::SHORT_TYPE, StringComparison::OrdinalIgnoreCase)) return ScanValueType::SHORT_TYPE;
        if (String::Equals(s, CONSTANT::INT_TYPE, StringComparison::OrdinalIgnoreCase)) return ScanValueType::INT_TYPE;
        if (String::Equals(s, CONSTANT::LONG_TYPE, StringComparison::OrdinalIgnoreCase)) return ScanValueType::LONG_TYPE;
        if (String::Equals(s, CONSTANT::BYTE_DOUBLE_TYPE, StringComparison::OrdinalIgnoreCase)) return ScanValueType::DOUBLE_TYPE;
        if (String::Equals(s, CONSTANT::BYTE_FLOAT_TYPE, StringComparison::OrdinalIgnoreCase)) return ScanValueType::FLOAT_TYPE;
        if (String::Equals(s, CONSTANT::BYTE_HEX_TYPE, StringComparison::OrdinalIgnoreCase)) return ScanValueType::HEX_TYPE;
        if (String::Equals(s, CONSTANT::BYTE_STRING_TYPE, StringComparison::OrdinalIgnoreCase)) return ScanValueType::STRING_TYPE;
        if (String::Equals(s, CONSTANT::BYTE_POINTER, StringComparison::OrdinalIgnoreCase)) return ScanValueType::POINTER_TYPE;
        throw gcnew Exception("GetValueTypeByString!!!");
    }

    String^ MemoryHelper::GetStringOfValueType(ScanValueType type)
    {
        switch (type)
        {
        case ScanValueType::ULONG_TYPE: return CONSTANT::BYTE_8_TYPE;
        case ScanValueType::UINT_TYPE: return CONSTANT::BYTE_4_TYPE;
        case ScanValueType::USHORT_TYPE: return CONSTANT::BYTE_2_TYPE;
        case ScanValueType::BYTE_TYPE: return CONSTANT::BYTE_TYPE;
        case ScanValueType::SBYTE_TYPE: return CONSTANT::SBYTE_TYPE;
        case ScanValueType::SHORT_TYPE: return CONSTANT::SHORT_TYPE;
        case ScanValueType::INT_TYPE: return CONSTANT::INT_TYPE;
        case ScanValueType::LONG_TYPE: return CONSTANT::LONG_TYPE;
        case ScanValueType::DOUBLE_TYPE: return CONSTANT::BYTE_DOUBLE_TYPE;
        case ScanValueType::FLOAT_TYPE: return CONSTANT::BYTE_FLOAT_TYPE;
        case ScanValueType::HEX_TYPE: return CONSTANT::BYTE_HEX_TYPE;
        case ScanValueType::STRING_TYPE: return CONSTANT::BYTE_STRING_TYPE;
        case ScanValueType::POINTER_TYPE: return CONSTANT::BYTE_POINTER;
        default: throw gcnew Exception("GetStringOfValueType!!!");
        }
    }

    PS4_Cheater::CompareType MemoryHelper::GetCompareByString(String^ s)
    {
        if (s == CONSTANT::EXACT_VALUE) return PS4_Cheater::CompareType::EXACT_VALUE;
        if (s == CONSTANT::FUZZY_VALUE) return PS4_Cheater::CompareType::FUZZY_VALUE;
        if (s == CONSTANT::INCREASED_VALUE) return PS4_Cheater::CompareType::INCREASED_VALUE;
        if (s == CONSTANT::INCREASED_VALUE_BY) return PS4_Cheater::CompareType::INCREASED_VALUE_BY;
        if (s == CONSTANT::DECREASED_VALUE) return PS4_Cheater::CompareType::DECREASED_VALUE;
        if (s == CONSTANT::DECREASED_VALUE_BY) return PS4_Cheater::CompareType::DECREASED_VALUE_BY;
        if (s == CONSTANT::BIGGER_THAN) return PS4_Cheater::CompareType::BIGGER_THAN_VALUE;
        if (s == CONSTANT::SMALLER_THAN) return PS4_Cheater::CompareType::SMALLER_THAN_VALUE;
        if (s == CONSTANT::CHANGED_VALUE) return PS4_Cheater::CompareType::CHANGED_VALUE;
        if (s == CONSTANT::UNCHANGED_VALUE) return PS4_Cheater::CompareType::UNCHANGED_VALUE;
        if (s == CONSTANT::BETWEEN_VALUE) return PS4_Cheater::CompareType::BETWEEN_VALUE;
        if (s == CONSTANT::UNKNOWN_INITIAL_VALUE) return PS4_Cheater::CompareType::UNKNOWN_INITIAL_VALUE;
        throw gcnew Exception("compareType???");
    }

    void MemoryHelper::InitMemoryHandler(String^ valueType, String^ compareType, bool aligned, int typeLength)
    {
        ValueType = GetValueTypeByString(valueType);
        CompareType = GetCompareByString(compareType);
        InitMemoryHandler(ValueType, CompareType, aligned, typeLength);
    }

    void MemoryHelper::InitNextScanMemoryHandler(PS4_Cheater::CompareType compareType)
    {
        if (ValueType == ScanValueType::HEX_TYPE)
            Length *= 2;
        InitMemoryHandler(ValueType, compareType, Alignment != 1, Length);
    }

#define HANDLERS(toText, toHex, fromText, fromHex, size, align) \
    BytesToString = gcnew BytesToStringHandler(&Convert_::toText); \
    BytesToHexString = gcnew BytesToStringHandler(&Convert_::toHex); \
    StringToBytes = gcnew StringToBytesHandler(&Convert_::fromText); \
    HexStringToBytes = gcnew StringToBytesHandler(&Convert_::fromHex); \
    Length = size; Alignment = align

    void MemoryHelper::InitMemoryHandler(ScanValueType valueType, PS4_Cheater::CompareType compareType,
        bool aligned, int typeLength)
    {
        ValueType = valueType;
        CompareType = compareType;

        switch (valueType)
        {
        case ScanValueType::DOUBLE_TYPE: HANDLERS(Double_, Hex64, ToDouble, HexToDouble, 8, aligned ? 4 : 1); break;
        case ScanValueType::FLOAT_TYPE: HANDLERS(Float, Hex32, ToFloat, HexToFloat, 4, aligned ? 4 : 1); break;
        case ScanValueType::ULONG_TYPE: HANDLERS(U64, Hex64, To64, HexTo64, 8, aligned ? 4 : 1); break;
        case ScanValueType::UINT_TYPE: HANDLERS(U32, Hex32, To32, HexTo32, 4, aligned ? 4 : 1); break;
        case ScanValueType::USHORT_TYPE: HANDLERS(U16, Hex16, To16, HexTo16, 2, aligned ? 2 : 1); break;
        case ScanValueType::BYTE_TYPE: HANDLERS(U8, Hex8, To8, HexTo8, 1, 1); break;
        case ScanValueType::LONG_TYPE: HANDLERS(I64, IHex64, ToI64, HexToI64, 8, aligned ? 4 : 1); break;
        case ScanValueType::INT_TYPE: HANDLERS(I32, IHex32, ToI32, HexToI32, 4, aligned ? 4 : 1); break;
        case ScanValueType::SHORT_TYPE: HANDLERS(I16, IHex16, ToI16, HexToI16, 2, aligned ? 2 : 1); break;
        case ScanValueType::SBYTE_TYPE: HANDLERS(I8, IHex8, ToI8, HexToI8, 1, 1); break;
        case ScanValueType::HEX_TYPE:
        case ScanValueType::STRING_TYPE:
        {
            bool hex = valueType == ScanValueType::HEX_TYPE;
            BytesToString = hex ? gcnew BytesToStringHandler(&Convert_::Hex)
                                : gcnew BytesToStringHandler(&Convert_::Text);
            BytesToHexString = gcnew BytesToStringHandler(&Convert_::Hex);
            StringToBytes = hex ? gcnew StringToBytesHandler(&MemoryHelper::string_to_hex_bytes)
                                : gcnew StringToBytesHandler(&Convert_::ToText);
            HexStringToBytes = nullptr;
            Alignment = 1;
            Length = hex ? typeLength / 2 : typeLength;
            break;
        }
        }

        if (compareType == PS4_Cheater::CompareType::FUZZY_VALUE)
        {
            if (valueType == ScanValueType::FLOAT_TYPE)
                Comparer = gcnew ComparatorHandler(this, &MemoryHelper::Fuzzy<float>);
            else if (valueType == ScanValueType::DOUBLE_TYPE)
                Comparer = gcnew ComparatorHandler(this, &MemoryHelper::Fuzzy<double>);
        }
        else if (compareType == PS4_Cheater::CompareType::POINTER_VALUE)
        {
            if (valueType != ScanValueType::ULONG_TYPE)
                throw gcnew Exception("Pointer Type!!!");
            Comparer = gcnew ComparatorHandler(this, &MemoryHelper::Between<UInt64>);
        }
        else
        {
            switch (valueType)
            {
            case ScanValueType::DOUBLE_TYPE: SelectComparer<double>(compareType); break;
            case ScanValueType::FLOAT_TYPE: SelectComparer<float>(compareType); break;
            case ScanValueType::ULONG_TYPE: SelectComparer<UInt64>(compareType); break;
            case ScanValueType::UINT_TYPE: SelectComparer<UInt32>(compareType); break;
            case ScanValueType::USHORT_TYPE: SelectComparer<UInt16>(compareType); break;
            case ScanValueType::BYTE_TYPE: SelectComparer<Byte>(compareType); break;
            case ScanValueType::LONG_TYPE: SelectComparer<Int64>(compareType); break;
            case ScanValueType::INT_TYPE: SelectComparer<Int32>(compareType); break;
            case ScanValueType::SHORT_TYPE: SelectComparer<Int16>(compareType); break;
            case ScanValueType::SBYTE_TYPE: SelectComparer<SByte>(compareType); break;
            case ScanValueType::HEX_TYPE:
            case ScanValueType::STRING_TYPE:
                if (compareType == PS4_Cheater::CompareType::EXACT_VALUE)
                    Comparer = gcnew ComparatorHandler(this, &MemoryHelper::EqualBytes);
                break;
            }
        }

        if (compareType == PS4_Cheater::CompareType::NONE)
            return;
        ParseFirstValue = !(compareType == PS4_Cheater::CompareType::UNKNOWN_INITIAL_VALUE
            || compareType == PS4_Cheater::CompareType::INCREASED_VALUE
            || compareType == PS4_Cheater::CompareType::DECREASED_VALUE
            || compareType == PS4_Cheater::CompareType::POINTER_VALUE);
        ParseSecondValue = compareType == PS4_Cheater::CompareType::BETWEEN_VALUE;
    }
#undef HANDLERS
}
