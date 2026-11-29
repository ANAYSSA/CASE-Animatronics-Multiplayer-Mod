#import <Foundation/Foundation.h>
#import <arpa/inet.h>
#import <ifaddrs.h>
#import <net/if.h>
#include <cassert>

extern NSArray<NSString *> *CaseAddressesOnInterfaces(const struct ifaddrs *);

int main() {
    @autoreleasepool {
        const char *names[]={"utun0","pdp_ip0","bridge100","en4","en0","en2"};
        const char *ips[]={"10.0.0.1","100.64.0.8","172.20.10.1","169.254.3.7","192.168.40.25","127.0.0.1"};
        ifaddrs rows[6]={}; sockaddr_in addresses[6]={};
        for (int i=0;i<6;i++) {
            addresses[i].sin_family=AF_INET; inet_pton(AF_INET,ips[i],&addresses[i].sin_addr);
            rows[i].ifa_addr=(sockaddr *)&addresses[i]; rows[i].ifa_name=const_cast<char *>(names[i]);
            rows[i].ifa_flags=IFF_UP|IFF_RUNNING; rows[i].ifa_next=i<5 ? &rows[i+1] : nullptr;
        }
        NSArray *lines=CaseAddressesOnInterfaces(rows);
        assert(lines.count==3);
        assert([lines[0] containsString:@"192.168.40.25"] && [lines[1] containsString:@"172.20.10.1"]);
        assert([lines[2] containsString:@"169.254.3.7"]);
        rows[4].ifa_flags=0; rows[2].ifa_flags=0;
        lines=CaseAddressesOnInterfaces(rows);
        assert(lines.count==2 && [lines[0] containsString:@"Wi-Fi"] && [lines[1] containsString:@"Прямое соединение"]);
        assert(CaseAddressesOnInterfaces(nullptr).count==1);
    }
}
