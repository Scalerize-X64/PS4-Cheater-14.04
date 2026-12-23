#pragma once

namespace PS4_Cheater
{
    using namespace System;

    ref class GameInfo
    {
    public:
        String^ GameID;
        String^ Version;
        GameInfo();
    };

    ref class CONSTANT abstract sealed
    {
    public:
        literal unsigned int SAVE_FLAG_NONE = 0x0;
        literal unsigned int SAVE_FLAG_LOCK = 0x1;
        literal unsigned int SAVE_FLAG_MODIFED = 0x2;

        literal unsigned int SECTION_EXECUTABLE = 0x5;

        literal unsigned int MAJOR_VERSION = 1;
        literal unsigned int SECONDARY_VERSION = 6;
        literal unsigned int THIRD_VERSION = 0;

        literal String^ EXACT_VALUE = "Exact Value";
        literal String^ FUZZY_VALUE = "Fuzzy Value";
        literal String^ INCREASED_VALUE = "Increased Value";
        literal String^ INCREASED_VALUE_BY = "Increased Value By";
        literal String^ DECREASED_VALUE = "Decreased Value";
        literal String^ DECREASED_VALUE_BY = "Decreased Value By";
        literal String^ BIGGER_THAN = "Bigger Than";
        literal String^ SMALLER_THAN = "Smaller Than";
        literal String^ CHANGED_VALUE = "Changed Value";
        literal String^ UNCHANGED_VALUE = "Unchanged Value";
        literal String^ BETWEEN_VALUE = "Between Value";
        literal String^ UNKNOWN_INITIAL_VALUE = "Unknown Initial Value";

        literal String^ BYTE_TYPE = "Byte";
        literal String^ BYTE_1_TYPE = "1 Byte";
        literal String^ BYTE_2_TYPE = "2 Bytes";
        literal String^ BYTE_4_TYPE = "4 Bytes";
        literal String^ BYTE_8_TYPE = "8 Bytes";
        literal String^ SBYTE_TYPE = "Signed Byte";
        literal String^ SHORT_TYPE = "Signed 2 Bytes";
        literal String^ INT_TYPE = "Signed 4 Bytes";
        literal String^ LONG_TYPE = "Signed 8 Bytes";
        literal String^ BYTE_FLOAT_TYPE = "Float";
        literal String^ BYTE_DOUBLE_TYPE = "Double";
        literal String^ BYTE_STRING_TYPE = "String";
        literal String^ BYTE_HEX_TYPE = "Hex";
        literal String^ BYTE_POINTER = "Pointer";

        literal String^ STOP = "Stop";
        literal String^ FIRST_SCAN = "First Scan";
        literal String^ NEW_SCAN = "New Scan";
        literal String^ NEXT_SCAN = "Next Scan";
        literal String^ REFRESH = "Refresh";

        static array<String^>^ SEARCH_VALUE_TYPE = gcnew array<String^>
        {
            BYTE_TYPE, BYTE_2_TYPE, BYTE_4_TYPE, BYTE_8_TYPE,
            SBYTE_TYPE, SHORT_TYPE, INT_TYPE, LONG_TYPE,
            BYTE_FLOAT_TYPE, BYTE_DOUBLE_TYPE, BYTE_STRING_TYPE, BYTE_HEX_TYPE
        };

        literal int MAX_PEEK_QUEUE = 4;
        literal int PEEK_BUFFER_LENGTH = 32 * 1024 * 1024;
    };

    public ref class Util
    {
    public:
        static int DefaultProcessID = 0;
        static int SceProcessID = 0;
        static int Version = 0;
        static String^ ConsoleIP = "";   // set on connect, used for FTP
    };

    ref class Config abstract sealed
    {
    public:
        static String^ fileName =
            System::IO::Path::GetFileName(System::Windows::Forms::Application::ExecutablePath);
        static bool addSetting(String^ key, String^ value);
        static String^ getSetting(String^ key);
        static bool updateSetting(String^ key, String^ newValue);
    };
}
