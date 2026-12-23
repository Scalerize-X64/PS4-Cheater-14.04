#pragma once
#include "MemoryHelper.h"

namespace PS4_Cheater
{
    using namespace System;
    using namespace System::Collections::Generic;
    using namespace System::Globalization;

    public enum class CheatType { DATA_TYPE, SIMPLE_POINTER_TYPE, NONE_TYPE };
    public enum class CheatOperatorType { DATA_TYPE, OFFSET_TYPE, ADDRESS_TYPE, SIMPLE_POINTER_TYPE, POINTER_TYPE, ARITHMETIC_TYPE };
    public enum class ToStringType { DATA_TYPE, ADDRESS_TYPE, ARITHMETIC_TYPE };
    public enum class ArithmeticType { ADD_TYPE, SUB_TYPE, MUL_TYPE, DIV_TYPE };

    public ref class CheatOperator
    {
    private:
        ScanValueType valueType;
    protected:
        MemoryHelper^ helper = gcnew MemoryHelper(true, 0);
    public:
        property PS4_Cheater::ProcessManager^ ProcessManager;
        property PS4_Cheater::CheatOperatorType CheatOperatorType;
        property ScanValueType ValueType
        {
            ScanValueType get() { return valueType; }
            void set(ScanValueType value)
            {
                valueType = value;
                helper->InitMemoryHandler(value, CompareType::NONE, false);
            }
        }

        CheatOperator(ScanValueType type, PS4_Cheater::ProcessManager^ manager)
        {
            ProcessManager = manager;
            ValueType = type;
        }

        void SetDataLength(int byteLength)
        {
            if (byteLength < 0) throw gcnew ArgumentOutOfRangeException("byteLength");
            if (valueType == ScanValueType::HEX_TYPE)
            {
                if (byteLength > Int32::MaxValue / 2)
                    throw gcnew ArgumentOutOfRangeException("byteLength");
                helper->InitMemoryHandler(valueType, CompareType::NONE, false, byteLength * 2);
            }
            else if (valueType == ScanValueType::STRING_TYPE)
                helper->InitMemoryHandler(valueType, CompareType::NONE, false, byteLength);
        }

        array<Byte>^ Get() { return Get(0); }
        virtual array<Byte>^ Get(int idx) { return nullptr; }
        virtual array<Byte>^ GetRuntime() { return nullptr; }
        virtual void Set(CheatOperator^ source) {}
        virtual void SetRuntime(CheatOperator^ source) {}
        virtual int GetSectionID() { return -1; }
        virtual bool Parse(array<String^>^ elements, int% startIdx, bool simpleFormat) { return false; }
        virtual String^ ToString(bool simple) { return nullptr; }
        virtual String^ Dump(bool simpleFormat) { return nullptr; }
        virtual String^ Display() { return nullptr; }
    };

    public ref class DataCheatOperator : CheatOperator
    {
    private:
        array<Byte>^ data;
        void CopyFrom(array<Byte>^ source)
        {
            if (source == nullptr) throw gcnew ArgumentNullException("source");
            if (helper->Length < 0 || source->Length < helper->Length)
                throw gcnew ArgumentException("The source value is shorter than the destination type.");
            data = gcnew array<Byte>(helper->Length);
            Buffer::BlockCopy(source, 0, data, 0, helper->Length);
        }
    public:
        DataCheatOperator(String^ text, ScanValueType type, PS4_Cheater::ProcessManager^ manager)
            : CheatOperator(type, manager)
        {
            if (text == nullptr) throw gcnew ArgumentNullException("text");
            if (type == ScanValueType::HEX_TYPE || type == ScanValueType::STRING_TYPE)
                helper->InitMemoryHandler(type, CompareType::NONE, false,
                    type == ScanValueType::HEX_TYPE ? NumberText::ParseBytes(text)->Length * 2
                        : System::Text::Encoding::Default->GetByteCount(text));
            data = helper->StringToBytes(text);
            if (data == nullptr || data->Length != helper->Length)
                throw gcnew FormatException("Cheat data does not match its selected type.");
            CheatOperatorType = PS4_Cheater::CheatOperatorType::DATA_TYPE;
        }
        DataCheatOperator(array<Byte>^ bytes, ScanValueType type, PS4_Cheater::ProcessManager^ manager)
            : CheatOperator(type, manager)
        {
            if (bytes == nullptr) throw gcnew ArgumentNullException("bytes");
            if (type == ScanValueType::HEX_TYPE)
            {
                if (bytes->Length > Int32::MaxValue / 2)
                    throw gcnew ArgumentOutOfRangeException("bytes");
                helper->InitMemoryHandler(type, CompareType::NONE, false, bytes->Length * 2);
            }
            else if (type == ScanValueType::STRING_TYPE)
                helper->InitMemoryHandler(type, CompareType::NONE, false, bytes->Length);
            if (bytes->Length != helper->Length)
                throw gcnew ArgumentException("Cheat data does not match its selected type.");
            data = safe_cast<array<Byte>^>(bytes->Clone());
            CheatOperatorType = PS4_Cheater::CheatOperatorType::DATA_TYPE;
        }
        DataCheatOperator(PS4_Cheater::ProcessManager^ manager)
            : CheatOperator(ScanValueType::NONE_TYPE, manager)
        {
            CheatOperatorType = PS4_Cheater::CheatOperatorType::DATA_TYPE;
        }

        virtual array<Byte>^ Get(int idx) override { return data; }
        virtual array<Byte>^ GetRuntime() override { return data; }
        virtual void Set(CheatOperator^ source) override { CopyFrom(source->Get()); }
        virtual void SetRuntime(CheatOperator^ source) override { CopyFrom(source->GetRuntime()); }
        void Set(String^ text) { CopyFrom(helper->StringToBytes(text)); }
        void Set(array<Byte>^ bytes) { CopyFrom(bytes); }
        virtual String^ ToString(bool simple) override { return helper->BytesToString(data); }
        virtual String^ Display() override { return helper->BytesToString(data); }

        virtual bool Parse(array<String^>^ elements, int% startIdx, bool simpleFormat) override
        {
            if (elements == nullptr || startIdx < 0 || startIdx + 1 >= elements->Length)
                return false;
            ValueType = MemoryHelper::GetValueTypeByString(elements[startIdx]);
            if (ValueType == ScanValueType::HEX_TYPE || ValueType == ScanValueType::STRING_TYPE)
                helper->InitMemoryHandler(ValueType, CompareType::NONE, false,
                    ValueType == ScanValueType::HEX_TYPE ? NumberText::ParseBytes(elements[startIdx + 1])->Length * 2
                        : System::Text::Encoding::Default->GetByteCount(elements[startIdx + 1]));
            data = helper->StringToBytes(elements[startIdx + 1]);
            if (data == nullptr || data->Length != helper->Length) return false;
            startIdx += 2;
            return true;
        }

        virtual String^ Dump(bool simpleFormat) override
        {
            return MemoryHelper::GetStringOfValueType(ValueType) + "|" + helper->BytesToString(data) + "|";
        }
    };

    public ref class OffsetCheatOperator : CheatOperator
    {
    public:
        property long long Offset;

        OffsetCheatOperator(long long offset, ScanValueType type, PS4_Cheater::ProcessManager^ manager)
            : CheatOperator(type, manager)
        {
            Offset = offset;
            CheatOperatorType = PS4_Cheater::CheatOperatorType::OFFSET_TYPE;
        }
        OffsetCheatOperator(PS4_Cheater::ProcessManager^ manager)
            : CheatOperator(ScanValueType::NONE_TYPE, manager)
        {
            CheatOperatorType = PS4_Cheater::CheatOperatorType::OFFSET_TYPE;
        }

        virtual array<Byte>^ Get(int idx) override { return BitConverter::GetBytes(Offset); }
        virtual array<Byte>^ GetRuntime() override { return BitConverter::GetBytes(Offset); }
        virtual void Set(CheatOperator^ source) override { Offset = BitConverter::ToInt64(source->Get(), 0); }
        virtual void SetRuntime(CheatOperator^ source) override { Offset = BitConverter::ToInt64(source->Get(), 0); }
        void Set(long long offset) { Offset = offset; }
        virtual String^ ToString(bool simple) override { return NumberText::Signed(Offset, "X"); }
        virtual String^ Display() override { return NumberText::Signed(Offset, "X"); }
        virtual String^ Dump(bool simpleFormat) override { return "+" + Offset.ToString("X"); }

        virtual bool Parse(array<String^>^ elements, int% startIdx, bool simpleFormat) override
        {
            if (elements == nullptr || startIdx < 0 || startIdx >= elements->Length)
                return false;
            long long parsed;
            if (!Int64::TryParse(elements[startIdx], NumberStyles::HexNumber, nullptr, parsed))
                return false;
            Offset = parsed;
            startIdx += 1;
            return true;
        }
    };

    public ref class AddressCheatOperator : CheatOperator
    {
    private:
        bool SetFromSection(int sectionID, String^ offsetText)
        {
            if (ProcessManager == nullptr || sectionID >= ProcessManager->MappedSectionList->Count || sectionID < 0)
                return false;
            UInt64 offset;
            if (!UInt64::TryParse(offsetText, NumberStyles::HexNumber, nullptr, offset))
                return false;
            MappedSection^ section = ProcessManager->MappedSectionList[sectionID];
            if (offset >= (UInt64)section->Length) return false;
            UInt64 start = section->Start;
            if (UInt64::MaxValue - start < offset) return false;
            Address = offset + start;
            return true;
        }
    public:
        property UInt64 Address;

        AddressCheatOperator(UInt64 address, PS4_Cheater::ProcessManager^ manager)
            : CheatOperator(ScanValueType::ULONG_TYPE, manager)
        {
            Address = address;
            CheatOperatorType = PS4_Cheater::CheatOperatorType::ADDRESS_TYPE;
        }
        AddressCheatOperator(PS4_Cheater::ProcessManager^ manager)
            : CheatOperator(ScanValueType::ULONG_TYPE, manager)
        {
            CheatOperatorType = PS4_Cheater::CheatOperatorType::ADDRESS_TYPE;
        }

        virtual array<Byte>^ Get(int idx) override { return BitConverter::GetBytes(Address); }
        virtual array<Byte>^ GetRuntime() override { return helper->ReadMemory(Address, helper->Length); }
        virtual int GetSectionID() override { return ProcessManager->MappedSectionList->GetMappedSectionID(Address); }
        virtual void Set(CheatOperator^ source) override { Address = BitConverter::ToUInt64(source->Get(), 0); }
        virtual void SetRuntime(CheatOperator^ source) override { helper->WriteMemory(Address, source->GetRuntime()); }
        virtual String^ Display() override { return NumberText::Address(Address); }
        virtual String^ ToString() override { return Address.ToString("X"); }

        String^ DumpOldFormat()
        {
            int id = GetSectionID();
            if (id < 0) throw gcnew InvalidOperationException("The cheat address is outside the selected process maps.");
            MappedSection^ section = ProcessManager->MappedSectionList[id];
            return id.ToString() + "|" + String::Format("{0:X}", Address - section->Start) + "|";
        }

        virtual String^ Dump(bool simpleFormat) override
        {
            int id = GetSectionID();
            if (id < 0) throw gcnew InvalidOperationException("The cheat address is outside the selected process maps.");
            MappedSection^ section = ProcessManager->MappedSectionList[id];
            return String::Format("@{0:X}_{1}_{2:X}", Address, id, Address - section->Start);
        }

        virtual bool Parse(array<String^>^ elements, int% startIdx, bool simpleFormat) override
        {
            if (!simpleFormat || elements == nullptr || startIdx < 0 || startIdx >= elements->Length)
                return false;

            array<String^>^ parts = elements[startIdx++]->Split('_');
            if (parts->Length < 3 || !parts[0]->StartsWith("@")) return false;
            int sectionID;
            if (!Int32::TryParse(parts[1], sectionID)) return false;
            if (!SetFromSection(sectionID, parts[2])) return false;
            return true;
        }

        bool ParseOldFormat(array<String^>^ elements, int% startIdx)
        {
            if (elements == nullptr || startIdx < 0 || startIdx + 1 >= elements->Length)
                return false;
            int sectionID;
            if (!Int32::TryParse(elements[startIdx], sectionID) ||
                !SetFromSection(sectionID, elements[startIdx + 1]))
                return false;
            startIdx += 2;
            return true;
        }
    };

    public ref class SimplePointerCheatOperator : CheatOperator
    {
    private:
        AddressCheatOperator^ base_;
        List<OffsetCheatOperator^>^ offsets;

        UInt64 GetAddress()
        {
            if (base_ == nullptr || offsets == nullptr)
                throw gcnew InvalidOperationException("The pointer cheat is incomplete.");
            UInt64 address = BitConverter::ToUInt64(base_->GetRuntime(), 0);
            int i = 0;
            for (; i < offsets->Count - 1; ++i)
                address = BitConverter::ToUInt64(
                    helper->ReadMemory((UInt64)((long long)address + offsets[i]->Offset), 8), 0);
            if (i < offsets->Count)
                address += (UInt64)offsets[i]->Offset;
            return address;
        }

    public:
        SimplePointerCheatOperator(AddressCheatOperator^ address, List<OffsetCheatOperator^>^ list,
            ScanValueType type, PS4_Cheater::ProcessManager^ manager)
            : CheatOperator(type, manager)
        {
            base_ = address;
            offsets = list;
            CheatOperatorType = PS4_Cheater::CheatOperatorType::SIMPLE_POINTER_TYPE;
        }

        SimplePointerCheatOperator(PS4_Cheater::ProcessManager^ manager)
            : CheatOperator(ScanValueType::NONE_TYPE, manager)
        {
            base_ = gcnew AddressCheatOperator(manager);
            offsets = gcnew List<OffsetCheatOperator^>();
            CheatOperatorType = PS4_Cheater::CheatOperatorType::SIMPLE_POINTER_TYPE;
        }

        virtual array<Byte>^ Get(int idx) override { return base_->Get(); }
        virtual array<Byte>^ GetRuntime() override { return helper->ReadMemory(GetAddress(), helper->Length); }
        virtual int GetSectionID() override { return ProcessManager->MappedSectionList->GetMappedSectionID(GetAddress()); }
        virtual void Set(CheatOperator^ source) override { throw gcnew Exception("Pointer Set!!"); }
        virtual String^ Display() override { return "p->" + NumberText::Address(GetAddress()); }

        virtual void SetRuntime(CheatOperator^ source) override
        {
            array<Byte>^ buf = gcnew array<Byte>(helper->Length);
            Buffer::BlockCopy(source->GetRuntime(), 0, buf, 0, helper->Length);
            helper->WriteMemory(GetAddress(), buf);
        }

        virtual bool Parse(array<String^>^ elements, int% startIdx, bool simpleFormat) override
        {
            if (elements == nullptr || startIdx < 0 || startIdx + 1 >= elements->Length)
                return false;
            ValueType = MemoryHelper::GetValueTypeByString(elements[startIdx]);
            array<String^>^ parts = elements[startIdx + 1]->Split('+');
            if (parts->Length < 1) return false;
            int idx = 0;
            if (!base_->Parse(parts, idx, simpleFormat)) return false;
            offsets->Clear();
            for (int i = 1; i < parts->Length; ++i)
            {
                OffsetCheatOperator^ offset = gcnew OffsetCheatOperator(ProcessManager);
                if (!offset->Parse(parts, idx, simpleFormat)) return false;
                offsets->Add(offset);
            }
            startIdx += 2;
            return true;
        }

        virtual String^ Dump(bool simpleFormat) override
        {
            String^ result = MemoryHelper::GetStringOfValueType(ValueType) + "|" + base_->Dump(simpleFormat);
            for each (OffsetCheatOperator^ offset in offsets)
                result += offset->Dump(simpleFormat);
            return result;
        }
    };

    public ref class BinaryArithmeticCheatOperator : CheatOperator
    {
    private:
        PS4_Cheater::ArithmeticType operation;
    public:
        property CheatOperator^ Left;
        property CheatOperator^ Right;

        BinaryArithmeticCheatOperator(CheatOperator^ left, CheatOperator^ right,
            PS4_Cheater::ArithmeticType type, PS4_Cheater::ProcessManager^ manager)
            : CheatOperator(left->ValueType, manager)
        {
            Left = left;
            Right = right;
            operation = type;
            CheatOperatorType = PS4_Cheater::CheatOperatorType::ARITHMETIC_TYPE;
        }

        virtual array<Byte>^ Get(int idx) override { return idx == 0 ? Left->Get() : Right->Get(); }

        array<Byte>^ GetRuntime(int idx)
        {
            if (Left == nullptr || Right == nullptr)
                throw gcnew InvalidOperationException("The arithmetic cheat is incomplete.");

            array<Byte>^ a = Left->GetRuntime();
            array<Byte>^ b = Right->GetRuntime();
            if (a == nullptr || b == nullptr || a->Length < helper->Length || b->Length < helper->Length)
                throw gcnew InvalidOperationException("The arithmetic operands have incompatible data lengths.");

            switch (ValueType)
            {
            case ScanValueType::BYTE_TYPE:
            {
                Byte x = a[0], y = b[0], result;
                switch (operation)
                {
                case ArithmeticType::ADD_TYPE: result = (Byte)(x + y); break;
                case ArithmeticType::SUB_TYPE: result = (Byte)(x - y); break;
                case ArithmeticType::MUL_TYPE: result = (Byte)(x * y); break;
                case ArithmeticType::DIV_TYPE: if (y == 0) throw gcnew DivideByZeroException(); result = (Byte)(x / y); break;
                default: throw gcnew InvalidOperationException("Unknown arithmetic operation.");
                }
                return gcnew array<Byte>{ result };
            }
            case ScanValueType::USHORT_TYPE:
            {
                UInt16 x = BitConverter::ToUInt16(a, 0), y = BitConverter::ToUInt16(b, 0), result;
                switch (operation)
                {
                case ArithmeticType::ADD_TYPE: result = (UInt16)(x + y); break;
                case ArithmeticType::SUB_TYPE: result = (UInt16)(x - y); break;
                case ArithmeticType::MUL_TYPE: result = (UInt16)((UInt32)x * (UInt32)y); break;
                case ArithmeticType::DIV_TYPE: if (y == 0) throw gcnew DivideByZeroException(); result = (UInt16)(x / y); break;
                default: throw gcnew InvalidOperationException("Unknown arithmetic operation.");
                }
                return BitConverter::GetBytes(result);
            }
            case ScanValueType::UINT_TYPE:
            {
                UInt32 x = BitConverter::ToUInt32(a, 0), y = BitConverter::ToUInt32(b, 0), result;
                switch (operation)
                {
                case ArithmeticType::ADD_TYPE: result = x + y; break;
                case ArithmeticType::SUB_TYPE: result = x - y; break;
                case ArithmeticType::MUL_TYPE: result = x * y; break;
                case ArithmeticType::DIV_TYPE: if (y == 0) throw gcnew DivideByZeroException(); result = x / y; break;
                default: throw gcnew InvalidOperationException("Unknown arithmetic operation.");
                }
                return BitConverter::GetBytes(result);
            }
            case ScanValueType::ULONG_TYPE:
            {
                UInt64 x = BitConverter::ToUInt64(a, 0), y = BitConverter::ToUInt64(b, 0), result;
                switch (operation)
                {
                case ArithmeticType::ADD_TYPE: result = x + y; break;
                case ArithmeticType::SUB_TYPE: result = x - y; break;
                case ArithmeticType::MUL_TYPE: result = x * y; break;
                case ArithmeticType::DIV_TYPE: if (y == 0) throw gcnew DivideByZeroException(); result = x / y; break;
                default: throw gcnew InvalidOperationException("Unknown arithmetic operation.");
                }
                return BitConverter::GetBytes(result);
            }
            case ScanValueType::SBYTE_TYPE:
            {
                SByte x = (SByte)a[0], y = (SByte)b[0]; int result = 0;
                switch (operation)
                {
                case ArithmeticType::ADD_TYPE: result = x + y; break;
                case ArithmeticType::SUB_TYPE: result = x - y; break;
                case ArithmeticType::MUL_TYPE: result = x * y; break;
                case ArithmeticType::DIV_TYPE: if (y == 0) throw gcnew DivideByZeroException(); result = x / y; break;
                default: throw gcnew InvalidOperationException("Unknown arithmetic operation.");
                }
                return gcnew array<Byte>{ (Byte)(SByte)result };
            }
            case ScanValueType::SHORT_TYPE:
            {
                Int16 x = BitConverter::ToInt16(a, 0), y = BitConverter::ToInt16(b, 0); int result = 0;
                switch (operation)
                {
                case ArithmeticType::ADD_TYPE: result = x + y; break;
                case ArithmeticType::SUB_TYPE: result = x - y; break;
                case ArithmeticType::MUL_TYPE: result = x * y; break;
                case ArithmeticType::DIV_TYPE: if (y == 0) throw gcnew DivideByZeroException(); result = x / y; break;
                default: throw gcnew InvalidOperationException("Unknown arithmetic operation.");
                }
                return BitConverter::GetBytes((Int16)result);
            }
            case ScanValueType::INT_TYPE:
            {
                UInt32 ux = BitConverter::ToUInt32(a, 0), uy = BitConverter::ToUInt32(b, 0), ur = 0;
                Int32 x = BitConverter::ToInt32(a, 0), y = BitConverter::ToInt32(b, 0);
                switch (operation)
                {
                case ArithmeticType::ADD_TYPE: ur = ux + uy; break;
                case ArithmeticType::SUB_TYPE: ur = ux - uy; break;
                case ArithmeticType::MUL_TYPE: ur = ux * uy; break;
                case ArithmeticType::DIV_TYPE: if (y == 0) throw gcnew DivideByZeroException(); return BitConverter::GetBytes(x / y);
                default: throw gcnew InvalidOperationException("Unknown arithmetic operation.");
                }
                return BitConverter::GetBytes(BitConverter::ToInt32(BitConverter::GetBytes(ur), 0));
            }
            case ScanValueType::LONG_TYPE:
            {
                UInt64 ux = BitConverter::ToUInt64(a, 0), uy = BitConverter::ToUInt64(b, 0), ur = 0;
                Int64 x = BitConverter::ToInt64(a, 0), y = BitConverter::ToInt64(b, 0);
                switch (operation)
                {
                case ArithmeticType::ADD_TYPE: ur = ux + uy; break;
                case ArithmeticType::SUB_TYPE: ur = ux - uy; break;
                case ArithmeticType::MUL_TYPE: ur = ux * uy; break;
                case ArithmeticType::DIV_TYPE: if (y == 0) throw gcnew DivideByZeroException(); return BitConverter::GetBytes(x / y);
                default: throw gcnew InvalidOperationException("Unknown arithmetic operation.");
                }
                return BitConverter::GetBytes(BitConverter::ToInt64(BitConverter::GetBytes(ur), 0));
            }
            case ScanValueType::FLOAT_TYPE:
            {
                float x = BitConverter::ToSingle(a, 0), y = BitConverter::ToSingle(b, 0), result;
                switch (operation)
                {
                case ArithmeticType::ADD_TYPE: result = x + y; break;
                case ArithmeticType::SUB_TYPE: result = x - y; break;
                case ArithmeticType::MUL_TYPE: result = x * y; break;
                case ArithmeticType::DIV_TYPE: result = x / y; break;
                default: throw gcnew InvalidOperationException("Unknown arithmetic operation.");
                }
                return BitConverter::GetBytes(result);
            }
            case ScanValueType::DOUBLE_TYPE:
            {
                double x = BitConverter::ToDouble(a, 0), y = BitConverter::ToDouble(b, 0), result;
                switch (operation)
                {
                case ArithmeticType::ADD_TYPE: result = x + y; break;
                case ArithmeticType::SUB_TYPE: result = x - y; break;
                case ArithmeticType::MUL_TYPE: result = x * y; break;
                case ArithmeticType::DIV_TYPE: result = x / y; break;
                default: throw gcnew InvalidOperationException("Unknown arithmetic operation.");
                }
                return BitConverter::GetBytes(result);
            }
            default:
                throw gcnew InvalidOperationException("Arithmetic is supported only for numeric data types.");
            }
        }

        virtual void Set(CheatOperator^ source) override { throw gcnew Exception("Set BinaryArithmeticCheatOperator"); }
        virtual void SetRuntime(CheatOperator^ source) override { throw gcnew Exception("SetRuntime BinaryArithmeticCheatOperator"); }
        virtual String^ Display() override { return ""; }
        virtual String^ Dump(bool simpleFormat) override { return Left->Dump(simpleFormat) + Right->Dump(simpleFormat); }

        virtual bool Parse(array<String^>^ elements, int% startIdx, bool simpleFormat) override
        {
            // The inverted checks on Left and Right match the original
            if (Left == nullptr || Right == nullptr || elements == nullptr ||
                startIdx < 0 || startIdx >= elements->Length ||
                !Left->Parse(elements, startIdx, simpleFormat)) return false;
            if (startIdx >= elements->Length) return false;
            String^ symbol = elements[startIdx];
            if (symbol == "+") operation = PS4_Cheater::ArithmeticType::ADD_TYPE;
            else if (symbol == "-") operation = PS4_Cheater::ArithmeticType::SUB_TYPE;
            else if (symbol == "*") operation = PS4_Cheater::ArithmeticType::MUL_TYPE;
            else if (symbol == "/") operation = PS4_Cheater::ArithmeticType::DIV_TYPE;
            else throw gcnew Exception("ArithmeticType parse!!!");
            ++startIdx;
            return Right->Parse(elements, startIdx, simpleFormat);
        }
    };

    public ref class Cheat
    {
    protected:
        PS4_Cheater::ProcessManager^ processManager;
        property CheatOperator^ Source;
        property CheatOperator^ Destination;
    public:
        property PS4_Cheater::CheatType CheatType;
        property String^ Description;
        property bool Lock;
        property bool AllowLock;

        Cheat(PS4_Cheater::ProcessManager^ manager) { processManager = manager; }
        virtual bool Parse(array<String^>^ elements) { return false; }
        CheatOperator^ GetSource() { return Source; }
        CheatOperator^ GetDestination() { return Destination; }
        void SetSource(CheatOperator^ value) { Source = value; }
    };

    public ref class DataCheat : Cheat
    {
    public:
        DataCheat(DataCheatOperator^ source, AddressCheatOperator^ dest, bool locked,
            String^ description, PS4_Cheater::ProcessManager^ manager) : Cheat(manager)
        {
            CheatType = PS4_Cheater::CheatType::DATA_TYPE;
            AllowLock = true;
            Source = source;
            Destination = dest;
            Destination->ValueType = Source->ValueType;
            Destination->SetDataLength(Source->Get()->Length);
            Lock = locked;
            Description = description;
        }
        DataCheat(PS4_Cheater::ProcessManager^ manager) : Cheat(manager)
        {
            Source = gcnew DataCheatOperator(manager);
            Destination = gcnew AddressCheatOperator(manager);
            CheatType = PS4_Cheater::CheatType::DATA_TYPE;
            AllowLock = true;
        }

        virtual bool Parse(array<String^>^ elements) override
        {
            if (elements == nullptr || elements->Length < 7) return false;
            int idx = 1;
            if (!safe_cast<AddressCheatOperator^>(Destination)->ParseOldFormat(elements, idx)) return false;
            if (!Source->Parse(elements, idx, true)) return false;
            if (idx + 1 >= elements->Length) return false;
            UInt64 lockValue;
            if (!UInt64::TryParse(elements[idx], NumberStyles::HexNumber, nullptr, lockValue)) return false;
            Lock = lockValue == 1;
            Description = elements[idx + 1];
            Destination->ValueType = Source->ValueType;
            Destination->SetDataLength(Source->Get()->Length);
            return true;
        }

        virtual String^ ToString() override
        {
            return "data|" + safe_cast<AddressCheatOperator^>(Destination)->DumpOldFormat()
                + Source->Dump(true) + (Lock ? "1" : "0") + "|" + Description + "|"
                + Destination->ToString() + "\n";
        }
    };

    public ref class SimplePointerCheat : Cheat
    {
    public:
        SimplePointerCheat(PS4_Cheater::ProcessManager^ manager) : Cheat(manager)
        {
            CheatType = PS4_Cheater::CheatType::SIMPLE_POINTER_TYPE;
            AllowLock = true;
        }
        SimplePointerCheat(CheatOperator^ source, CheatOperator^ dest, bool locked,
            String^ description, PS4_Cheater::ProcessManager^ manager) : Cheat(manager)
        {
            CheatType = PS4_Cheater::CheatType::SIMPLE_POINTER_TYPE;
            AllowLock = true;
            Source = source;
            Destination = dest;
            Destination->ValueType = Source->ValueType;
            if (Source->Get() != nullptr)
                Destination->SetDataLength(Source->Get()->Length);
            Lock = locked;
            Description = description;
        }

        virtual bool Parse(array<String^>^ elements) override
        {
            if (elements == nullptr || elements->Length < 9) return false;
            int idx = 1;
            if (elements[idx] == "address")
                Destination = gcnew AddressCheatOperator(processManager);
            else if (elements[idx] == "pointer")
                Destination = gcnew SimplePointerCheatOperator(processManager);
            else return false;
            ++idx;
            if (Destination == nullptr || !Destination->Parse(elements, idx, true)) return false;
            if (idx >= elements->Length) return false;

            if (elements[idx] == "data")
                Source = gcnew DataCheatOperator(processManager);
            else if (elements[idx] == "pointer")
                Source = gcnew SimplePointerCheatOperator(processManager);
            else return false;
            ++idx;
            if (Source == nullptr || !Source->Parse(elements, idx, true)) return false;
            if (idx + 1 >= elements->Length) return false;

            UInt64 lockValue;
            if (!UInt64::TryParse(elements[idx], NumberStyles::HexNumber, nullptr, lockValue)) return false;
            Lock = lockValue == 1;
            Description = elements[idx + 1];
            Destination->ValueType = Source->ValueType;
            if (Source->Get() != nullptr)
                Destination->SetDataLength(Source->Get()->Length);
            return true;
        }

        virtual String^ ToString() override
        {
            return "simple pointer|pointer|" + Destination->Dump(true) + "|data|" + Source->Dump(true)
                + (Lock ? "1" : "0") + "|" + Description + "|\n";
        }
    };

    ref class CheatList
    {
    private:
        List<Cheat^>^ cheats = gcnew List<Cheat^>();
    public:
        void Add(Cheat^ cheat) { cheats->Add(cheat); }
        void RemoveAt(int idx) { cheats->RemoveAt(idx); }
        bool Exist(Cheat^ cheat) { return false; }
        bool Exist(UInt64 destAddress) { return false; }
        void Clear() { cheats->Clear(); }
        property int Count { int get() { return cheats->Count; } }
        property Cheat^ default[int]
        {
            Cheat^ get(int i) { return cheats[i]; }
            void set(int i, Cheat^ value) { cheats[i] = value; }
        }

        bool LoadFile(String^ path, ProcessManager^ processManager, System::Windows::Forms::ComboBox^ comboBox);
        void SaveFile(String^ path, String^ processName, ProcessManager^ processManager);
    };
}
