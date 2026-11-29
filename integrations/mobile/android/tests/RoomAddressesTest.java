package org.casecoop.discovery;

import java.net.InetAddress;
import java.util.Arrays;

public class RoomAddressesTest {
    public static void main(String[] args) throws Exception {
        InetAddress link = InetAddress.getByName("169.254.15.42");
        InetAddress wifi = InetAddress.getByName("192.168.40.25");
        InetAddress loop = InetAddress.getByName("127.0.0.1");
        InetAddress ipv6 = InetAddress.getByName("::1");
        require(wifi.equals(RoomBrowser.selectIPv4(Arrays.asList(link, wifi, ipv6))));
        require(wifi.equals(RoomBrowser.selectIPv4(Arrays.asList(wifi, link, loop))));
        require(link.equals(RoomBrowser.selectIPv4(Arrays.asList(link, ipv6))));
        require(RoomBrowser.selectIPv4(Arrays.asList(loop, ipv6, null)) == null);
    }

    private static void require(boolean value) {
        if (!value) throw new AssertionError("Unexpected DNS-SD address");
    }
}
