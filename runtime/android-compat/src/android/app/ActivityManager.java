// SPDX-License-Identifier: GPL-3.0-or-later
package android.app;

/** Minimal ActivityManager shim for plugin memory/tier checks on webOS TV. */
public class ActivityManager {
    public static class MemoryInfo {
        public long availMem;
        public long totalMem;
        public long threshold;
        public boolean lowMemory;
    }

    public void getMemoryInfo(MemoryInfo outInfo) {
        if (outInfo == null) return;
        outInfo.totalMem = 1536L * 1024L * 1024L;
        outInfo.availMem = 512L * 1024L * 1024L;
        outInfo.threshold = 128L * 1024L * 1024L;
        outInfo.lowMemory = false;
    }

    public boolean isLowRamDevice() {
        return false;
    }

    public int getMemoryClass() {
        return 256;
    }

    public int getLargeMemoryClass() {
        return 512;
    }
}
