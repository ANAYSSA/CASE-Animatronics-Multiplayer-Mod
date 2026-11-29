#import <Foundation/Foundation.h>
#import <arpa/inet.h>
#import <ifaddrs.h>
#import <net/if.h>

NSArray<NSString *> *CaseAddressesOnInterfaces(const struct ifaddrs *interfaces) {
    NSMutableOrderedSet *wifi=[NSMutableOrderedSet orderedSet], *wired=[NSMutableOrderedSet orderedSet];
    NSMutableOrderedSet *linkLocal=[NSMutableOrderedSet orderedSet];
    for (const struct ifaddrs *entry=interfaces;entry;entry=entry->ifa_next) {
        if (!entry->ifa_addr || entry->ifa_addr->sa_family!=AF_INET || !(entry->ifa_flags & IFF_UP) ||
            !(entry->ifa_flags & IFF_RUNNING) || (entry->ifa_flags & (IFF_LOOPBACK|IFF_POINTOPOINT))) continue;
        NSString *interface=[NSString stringWithUTF8String:entry->ifa_name];
        BOOL primary=[interface isEqualToString:@"en0"];
        if (!primary && ![interface hasPrefix:@"en"] && ![interface hasPrefix:@"bridge"] && ![interface hasPrefix:@"ap"]) continue;
        struct in_addr address=((const struct sockaddr_in *)entry->ifa_addr)->sin_addr;
        uint32_t value=ntohl(address.s_addr);
        if (!(value>>24) || (value>>24)==127 || (value>>28)>=14) continue;
        char literal[INET_ADDRSTRLEN];
        if (!inet_ntop(AF_INET,&address,literal,sizeof literal)) continue;
        NSString *ip=[NSString stringWithUTF8String:literal];
        if ((value>>16)==0xa9fe) [linkLocal addObject:ip];
        else [(primary ? wifi : wired) addObject:ip];
    }
    NSMutableArray *lines=[NSMutableArray array];
    for (NSString *ip in wifi) [lines addObject:[@"Wi-Fi: " stringByAppendingString:ip]];
    for (NSString *ip in wired) [lines addObject:[@"Локальная сеть: " stringByAppendingString:ip]];
    if (!wifi.count && !wired.count) {
        [lines addObject:@"Подключите оба устройства к одной сети Wi-Fi или точке доступа. У iPhone пока нет IPv4-адреса этой сети."];
    }
    for (NSString *ip in linkLocal) [lines addObject:[NSString stringWithFormat:@"Прямое соединение: %@ (только на том же канале связи)",ip]];
    return lines;
}

NSArray<NSString *> *CaseRoomAddresses(void) {
    struct ifaddrs *interfaces=nullptr;
    if (getifaddrs(&interfaces)!=0) return CaseAddressesOnInterfaces(nullptr);
    NSArray<NSString *> *addresses=CaseAddressesOnInterfaces(interfaces);
    freeifaddrs(interfaces);
    return addresses;
}
