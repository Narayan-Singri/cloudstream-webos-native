// SPDX-License-Identifier: GPL-3.0-or-later
package android.app;

import android.content.res.Configuration;

/** Minimal UiModeManager shim reporting television UI mode on webOS TV. */
public class UiModeManager {
    public static final int MODE_NIGHT_AUTO = 0;
    public static final int MODE_NIGHT_NO = 1;
    public static final int MODE_NIGHT_YES = 2;

    public int getCurrentModeType() {
        return Configuration.UI_MODE_TYPE_TELEVISION;
    }

    public int getNightMode() {
        return MODE_NIGHT_YES;
    }
}
