#pragma once

namespace PS4_Cheater
{
    using namespace System;
    using namespace System::Collections::Generic;
    using namespace Be::Windows::Forms;

    public ref class MemoryViewByteProvider : IByteProvider
    {
    private:
        bool _hasChanges;
        ByteCollection^ _bytes;
        EventHandler^ changedHandlers;
        EventHandler^ lengthChangedHandlers;

        void OnChanged(EventArgs^ e)
        {
            _hasChanges = true;
            Changed(this, e);
        }

    public:
        property SortedSet<int>^ change_list;   // offsets edited but not saved

        virtual event EventHandler^ Changed
        {
            virtual void add(EventHandler^ handler) { changedHandlers += handler; }
            virtual void remove(EventHandler^ handler) { changedHandlers -= handler; }
            void raise(Object^ sender, EventArgs^ e)
            {
                EventHandler^ current = changedHandlers;
                if (current != nullptr) current(sender, e);
            }
        }
        virtual event EventHandler^ LengthChanged
        {
            virtual void add(EventHandler^ handler) { lengthChangedHandlers += handler; }
            virtual void remove(EventHandler^ handler) { lengthChangedHandlers -= handler; }
            void raise(Object^ sender, EventArgs^ e)
            {
                EventHandler^ current = lengthChangedHandlers;
                if (current != nullptr) current(sender, e);
            }
        }

        MemoryViewByteProvider(array<Byte>^ data)
        {
            _bytes = gcnew ByteCollection(data);
            change_list = gcnew SortedSet<int>();
        }

        MemoryViewByteProvider(ByteCollection^ bytes)
        {
            _bytes = bytes;
            change_list = gcnew SortedSet<int>();
        }

        virtual void ApplyChanges() { _hasChanges = false; }
        virtual void DeleteBytes(long long index, long long length) {}
        virtual void InsertBytes(long long index, array<Byte>^ bs) {}
        virtual bool HasChanges() { return _hasChanges; }
        virtual Byte ReadByte(long long index) { return _bytes[(int)index]; }
        virtual bool SupportsDeleteBytes() { return false; }
        virtual bool SupportsInsertBytes() { return false; }
        virtual bool SupportsWriteByte() { return true; }

        virtual void WriteByte(long long index, Byte value)
        {
            if (index < 0 || index >= _bytes->Count)
                throw gcnew ArgumentOutOfRangeException("index");
            _bytes[(int)index] = value;
            change_list->Add((int)index);
            OnChanged(EventArgs::Empty);
        }

        // Repeats pattern over "count" bytes, raising Changed only once
        void Fill(long long start, long long count, array<Byte>^ pattern)
        {
            if (pattern == nullptr || pattern->Length == 0) throw gcnew ArgumentException("pattern");
            if (start < 0 || count < 0 || start + count > _bytes->Count)
                throw gcnew ArgumentOutOfRangeException("start");
            for (int i = 0; i < (int)count; ++i)
            {
                _bytes[(int)start + i] = pattern[i % pattern->Length];
                change_list->Add((int)start + i);
            }
            OnChanged(EventArgs::Empty);
        }

        property ByteCollection^ Bytes { ByteCollection^ get() { return _bytes; } }
        virtual property long long Length { long long get() { return _bytes->Count; } }
        property long long Offset { long long get() { return 0; } }
    };
}
