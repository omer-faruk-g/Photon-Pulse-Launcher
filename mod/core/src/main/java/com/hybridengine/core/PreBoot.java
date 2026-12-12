package com.hybridengine.core;

import net.fabricmc.loader.api.entrypoint.PreLaunchEntrypoint;

/** preLaunch: modpack kilidi yalnızca kurulum profilinde (1.21.7-1.21.8) çalışır. */
public final class PreBoot implements PreLaunchEntrypoint {
    @Override
    public void onPreLaunch() {
        if (!Adapters.is(Adapters.V1_21_8)) return;
        try {
            Object o = Class.forName("com.hybridengine.pack.ModpackLock").getDeclaredConstructor().newInstance();
            ((PreLaunchEntrypoint) o).onPreLaunch();
        } catch (ReflectiveOperationException e) {
            ClientBoot.LOG.error("ModpackLock yuklenemedi", e);
        }
    }
}
