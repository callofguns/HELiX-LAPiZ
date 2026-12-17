#include "Motion.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #ifndef SPI_GETCLIENTAREAANIMATION
  #define SPI_GETCLIENTAREAANIMATION 0x1042
 #endif
#endif

namespace Motion
{
    bool systemAllowsAnimation()
    {
       #if JUCE_WINDOWS
        // Settings > Accessibility > Visual effects > Animation effects.
        BOOL enabled = TRUE;
        if (SystemParametersInfoW (SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0))
            return enabled != FALSE;
       #endif
        return true;
    }
}
