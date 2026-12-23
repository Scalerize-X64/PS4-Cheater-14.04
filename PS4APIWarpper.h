#pragma once

namespace PS4_Cheater
{
    public interface class PS4APIWarpper
    {
        void Connect();
        libdebug::ProcessInfo GetProcessInfo(int pid);
        libdebug::ProcessList^ GetProcessList();
    };
}
