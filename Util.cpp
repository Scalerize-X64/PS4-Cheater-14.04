#include "Util.h"
#include "ProcessManager.h"
#include "MemoryHelper.h"

using namespace System;
using namespace System::Collections::Generic;
using namespace System::Configuration;
using namespace libdebug;

namespace PS4_Cheater
{
    GameInfo::GameInfo()
    {
        GameID = "";
        Version = "";

        String^ processName = "";
        String^ sectionName = "";
        unsigned long long idOffset = 0;
        unsigned long long versionOffset = 0;
        int sectionProt = 0;

        switch (Util::Version)
        {
        case 1404:
            // Carried over from the older firmware entries; not verified on 14.04
            processName = "SceCdlgApp";
            sectionName = "libSceCdlgUtilServer.sprx";
            idOffset = 0xA0;
            versionOffset = 0xC8;
            sectionProt = 3;
            break;
        }

        try
        {
            ProcessManager^ processManager = gcnew ProcessManager();
            Nullable<ProcessInfo> maybeInfo = processManager->GetProcessInfo(processName);
            if (!maybeInfo.HasValue)
                return;
            ProcessInfo processInfo = maybeInfo.Value;

            MemoryHelper^ memoryHelper = gcnew MemoryHelper(false, processInfo.pid);
            MappedSectionList^ mappedSectionList = processManager->MappedSectionList;
            ProcessMap^ processMap = MemoryHelper::GetProcessMaps(processInfo.pid);
            if (processMap == nullptr)
                return;

            mappedSectionList->InitMemorySectionList(processMap);
            List<MappedSection^>^ sections =
                mappedSectionList->GetMappedSectionList(sectionName, sectionProt);

            if (sections->Count != 1)
                return;

            array<wchar_t>^ nul = { L'\0' };
            GameID = System::Text::Encoding::Default->GetString(
                memoryHelper->ReadMemory(sections[0]->Start + idOffset, 16))->Trim(nul);
            Version = System::Text::Encoding::Default->GetString(
                memoryHelper->ReadMemory(sections[0]->Start + versionOffset, 16))->Trim(nul);
        }
        catch (Exception^)
        {
        }
    }

    bool Config::addSetting(String^ key, String^ value)
    {
        try
        {
            System::Configuration::Configuration^ config =
                ConfigurationManager::OpenExeConfiguration(fileName);
            config->AppSettings->Settings->Add(key, value);
            config->Save();
            return true;
        }
        catch (Exception^)
        {
        }
        return false;
    }

    String^ Config::getSetting(String^ key)
    {
        try
        {
            System::Configuration::Configuration^ config =
                ConfigurationManager::OpenExeConfiguration(fileName);
            return config->AppSettings->Settings[key]->Value;
        }
        catch (Exception^)
        {
        }
        return "";
    }

    bool Config::updateSetting(String^ key, String^ newValue)
    {
        try
        {
            System::Configuration::Configuration^ config =
                ConfigurationManager::OpenExeConfiguration(fileName);
            config->AppSettings->Settings[key]->Value = newValue;
            config->Save();
            return true;
        }
        catch (Exception^)
        {
            addSetting(key, newValue);
        }
        return false;
    }
}
