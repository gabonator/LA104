#include <library.h>
#include "MainWnd.h"
#ifdef ENABLE_REMOTE
#include "../../common/remote/remote.h"
bool RemoteProcess();
#endif

CMainWnd app;

#ifdef _ARM
__attribute__((__section__(".entry")))
#endif
int _main(void)
{    
    app.Create();
    app.WindowMessage( CWnd::WmPaint );
#ifdef ENABLE_REMOTE
    if (REMOTE::Requested())
        REMOTE::Start("DS203 miniosc");
#endif

    BIOS::KEY::EKey key;
    while (app.IsRunning())
    {
#ifdef ENABLE_REMOTE
        if (!RemoteProcess())
            break;
#endif
	    key = BIOS::KEY::GetKey();
        if (key==BIOS::KEY::F4)
        {
            CWnd::m_pTop->Invalidate();

        }
        if (key != BIOS::KEY::None)
            app.WindowMessage(CWnd::WmKey, key);
		
        app.WindowMessage(CWnd::WmTick);
    }
    
    app.Destroy();
#ifdef ENABLE_REMOTE
    REMOTE::Stop(REMOTE::RunAfterExit()); // restarts the device if remote mode was active
#endif
    return 0;
}

void _HandleAssertion(const char* file, int line, const char* cond)
{
    BIOS::DBG::Print("Assertion failed in %s [%d]: %s\n", file, line, cond);
//    while (1);
}

