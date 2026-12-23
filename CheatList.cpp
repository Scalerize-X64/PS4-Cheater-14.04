#include "CheatList.h"

using namespace System;
using namespace System::IO;
using namespace System::Windows::Forms;

namespace PS4_Cheater
{
    bool CheatList::LoadFile(String^ path, ProcessManager^ processManager, ComboBox^ comboBox)
    {
        array<String^>^ lines = File::ReadAllLines(path);
        if (lines->Length < 2) return false;

        array<String^>^ header = lines[0]->Split('|');
        if (header->Length < 2 || String::IsNullOrWhiteSpace(header[1])) return false;

        array<String^>^ version = header[0]->Split('.');
        if (version->Length == 0 || String::IsNullOrWhiteSpace(version[0])) return false;
        UInt64 major = 0;
        UInt64 secondary = 0;
        UInt64::TryParse(version[0], major);
        if (version->Length > 1)
            UInt64::TryParse(version[1], secondary);

        if (major > CONSTANT::MAJOR_VERSION ||
            (major == CONSTANT::MAJOR_VERSION && secondary > CONSTANT::SECONDARY_VERSION))
            return false;

        if (comboBox == nullptr || comboBox->SelectedIndex < 0 && comboBox->Items->Count == 0)
            return false;
        String^ processName = header[1];
        if (processName != safe_cast<String^>(comboBox->SelectedItem))
            comboBox->SelectedItem = processName;
        if (processName != safe_cast<String^>(comboBox->SelectedItem))
        {
            MessageBox::Show("Invalid process or refresh processes first.");
            return false;
        }

        String^ gameId = header->Length > 2 && header[2]->Length >= 3 ? header[2]->Substring(3) : "";
        String^ gameVer = header->Length > 3 && header[3]->Length >= 4 ? header[3]->Substring(4) : "";

        if (gameId != "" && gameVer != "")
        {
            GameInfo^ info = gcnew GameInfo();
            if (info->GameID != gameId &&
                MessageBox::Show("Your Game ID(" + info->GameID + ") is different with cheat file(" + gameId + "), still load?",
                    "Invalid game ID", MessageBoxButtons::YesNo) != System::Windows::Forms::DialogResult::Yes)
                return false;
            if (info->Version != gameVer &&
                MessageBox::Show("Your game version(" + info->Version + ") is different with cheat file(" + gameVer + "), still load?",
                    "Invalid game version", MessageBoxButtons::YesNo) != System::Windows::Forms::DialogResult::Yes)
                return false;
        }

        for (int i = 1; i < lines->Length; ++i)
        {
            if (String::IsNullOrWhiteSpace(lines[i])) continue;
            try
            {
                array<String^>^ elements = lines[i]->Split('|');
                Cheat^ cheat = nullptr;

                if (elements->Length > 0 && elements[0] == "data")
                    cheat = gcnew DataCheat(processManager);
                else if (elements->Length > 0 && elements[0] == "simple pointer")
                    cheat = gcnew SimplePointerCheat(processManager);

                if (cheat == nullptr || !cheat->Parse(elements))
                {
                    if (elements->Length == 0 || elements[0] != "simple pointer")
                        MessageBox::Show("Invalid cheat entry (line " + (i + 1).ToString() + "): " + lines[i]);
                    continue;
                }
                cheats->Add(cheat);
            }
            catch (Exception^ ex)
            {
                MessageBox::Show("Skipped malformed cheat on line " + (i + 1).ToString() + ": " + ex->Message,
                    "Cheat file", MessageBoxButtons::OK, MessageBoxIcon::Warning);
            }
        }
        return true;
    }

    void CheatList::SaveFile(String^ path, String^ processName, ProcessManager^ processManager)
    {
        GameInfo^ info = gcnew GameInfo();
        String^ text = String::Format("{0}.{1}|{2}|ID:{3}|VER:{4}|FM:{5}\n",
            gcnew array<Object^>{ CONSTANT::MAJOR_VERSION, CONSTANT::SECONDARY_VERSION,
                processName, info->GameID, info->Version, Util::Version });

        for each (Cheat^ cheat in cheats)
            text += cheat->ToString();

        File::WriteAllText(path, text, gcnew System::Text::UTF8Encoding(false));
    }
}
