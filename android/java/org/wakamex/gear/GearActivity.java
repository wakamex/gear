package org.wakamex.gear;

import android.content.Context;
import android.net.ConnectivityManager;
import android.net.LinkProperties;
import android.net.Network;
import android.os.Bundle;
import org.libsdl.app.SDLActivity;

// gear's window on Android: SDL's activity, running main() from libmain.so (src/phone), which has SDL linked in.
public class GearActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] { "main" };
    }

    // The network changed (another network, such as Wi-Fi after mobile data, or a new address on the same
    // one): the app's connection to the computer, which the old network carried, is made again at once.
    static native void nativeNetworkChanged();

    private static String seen;  // the network and its addresses last told of, null before the first

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        ConnectivityManager cm = (ConnectivityManager) getSystemService(Context.CONNECTIVITY_SERVICE);
        if (cm == null) return;
        cm.registerDefaultNetworkCallback(new ConnectivityManager.NetworkCallback() {
            @Override
            public void onLinkPropertiesChanged(Network network, LinkProperties link) {
                String now = network + " " + link.getLinkAddresses();
                synchronized (GearActivity.class) {
                    boolean changed = seen != null && !seen.equals(now);  // (not the first, which is the network already used)
                    seen = now;
                    if (changed) {
                        try {
                            nativeNetworkChanged();
                        } catch (UnsatisfiedLinkError e) {
                            // (before the app's library is loaded: its first connection is made on this network anyway)
                        }
                    }
                }
            }
        });
    }
}
