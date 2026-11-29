// Bonjour APIs register and browse only the declared service type.
#import <Foundation/Foundation.h>
#import <arpa/inet.h>
#import <string.h>

static NSString *const Service = @"_casecoop._tcp.";
@interface CaseRooms : NSObject <NSNetServiceBrowserDelegate,NSNetServiceDelegate>
@property(strong) NSNetService *advert;
@property(strong) NSNetServiceBrowser *browser;
@property(strong) NSMutableSet<NSNetService *> *pending;
@property(strong) NSMutableArray<NSData *> *rows;
@end
@implementation CaseRooms
- (instancetype)init {
    if ((self=[super init])) {
        self.pending=[NSMutableSet set]; self.rows=[NSMutableArray array];
    }
    return self;
}
- (void)stopScan {
    self.browser.delegate=nil;
    [self.browser stop]; self.browser=nil;
    for (NSNetService *service in self.pending) { service.delegate=nil; [service stop]; }
    [self.pending removeAllObjects]; [self.rows removeAllObjects];
}
- (void)netServiceBrowser:(NSNetServiceBrowser *)b didFindService:(NSNetService *)s moreComing:(BOOL)m {
    if (b!=self.browser || self.pending.count>=128) return;
    [self.pending addObject:s]; s.delegate=self; [s resolveWithTimeout:4.0];
}
- (void)netServiceDidResolveAddress:(NSNetService *)s {
    if (![self.pending containsObject:s]) return;
    NSData *txt = s.TXTRecordData;
    NSData *value = txt ? [NSNetService dictionaryFromTXTRecordData:txt][@"d"] : nil;
    NSString *desc = value ? [[NSString alloc] initWithData:value encoding:NSUTF8StringEncoding] : nil;
    if (desc.length && desc.length<=240 && self.rows.count<128) {
        NSString *selected=nil;
        for (NSData *data in s.addresses) {
            if (data.length<sizeof(struct sockaddr_in)) continue;
            const struct sockaddr_in *addr=(const struct sockaddr_in *)data.bytes;
            char ip[INET_ADDRSTRLEN];
            if (addr->sin_family!=AF_INET || !inet_ntop(AF_INET,&addr->sin_addr,ip,sizeof(ip))) continue;
            uint32_t value=ntohl(addr->sin_addr.s_addr);
            if (!(value>>24) || (value>>24)==127 || (value>>28)>=14) continue;
            NSString *candidate=[NSString stringWithUTF8String:ip];
            if ((value>>16)!=0xa9fe) { selected=candidate; break; }
            if (!selected) selected=candidate;
        }
        if (selected) {
            NSString *row=[NSString stringWithFormat:@"%@|%ld|%@",selected,(long)s.port,desc];
            [self.rows addObject:[row dataUsingEncoding:NSUTF8StringEncoding]];
        }
    }
    s.delegate=nil; [s stop]; [self.pending removeObject:s];
}
- (void)netService:(NSNetService *)s didNotResolve:(NSDictionary *)e {
    s.delegate=nil; [self.pending removeObject:s];
}
@end
static CaseRooms *rooms(void) {
    static CaseRooms *value; static dispatch_once_t once;
    dispatch_once(&once, ^{value=[CaseRooms new];}); return value;
}
extern "C" void CaseRoomPublish(int port,const char *data) {
    NSString *description=data ? [NSString stringWithUTF8String:data] : @"";
    dispatch_async(dispatch_get_main_queue(), ^{
        CaseRooms *r=rooms();
        if (!port || (r.advert && r.advert.port!=port)) { [r.advert stop]; r.advert=nil; }
        if (!port) return;
        BOOL fresh=!r.advert;
        if (fresh) r.advert=[[NSNetService alloc] initWithDomain:@"local." type:Service name:NSUUID.UUID.UUIDString port:port];
        NSData *txt=[NSNetService dataFromTXTRecordDictionary:@{@"d":[description dataUsingEncoding:NSUTF8StringEncoding]}];
        [r.advert setTXTRecordData:txt]; if (fresh) [r.advert publish];
    });
}
extern "C" void CaseRoomStopScan(void) { dispatch_async(dispatch_get_main_queue(),^{[rooms() stopScan];}); }
extern "C" void CaseRoomScan(void) {
    dispatch_async(dispatch_get_main_queue(),^{
        CaseRooms *r=rooms(); [r stopScan];
        r.browser=[NSNetServiceBrowser new]; r.browser.delegate=r;
        [r.browser searchForServicesOfType:Service inDomain:@"local."];
    });
}
extern "C" int CaseRoomRead(void *buffer,int capacity) {
    __block int n=0;
    void (^readRow)(void)=^{
        NSMutableArray *rows=rooms().rows; NSData *d=rows.firstObject;
        if (!d) return;
        if ((NSUInteger)capacity>=d.length) {n=(int)d.length; memcpy(buffer,d.bytes,n);}
        [rows removeObjectAtIndex:0];
    };
    if (NSThread.isMainThread) readRow(); else dispatch_sync(dispatch_get_main_queue(),readRow);
    return n;
}
extern "C" void CaseRoomReset(void) { CaseRoomPublish(0,""); CaseRoomStopScan(); }
