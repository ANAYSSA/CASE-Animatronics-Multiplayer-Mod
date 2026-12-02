#import <UIKit/UIKit.h>
#import <QuartzCore/QuartzCore.h>
#import <CoreText/CoreText.h>
#import <arpa/inet.h>
#include "case_game.h"
#include "case_net.h"

extern NSArray<NSString *> *CaseRoomAddresses(void);
extern "C" void CaseRoomPublish(int, const char *);
extern "C" void CaseRoomScan(void);
extern "C" void CaseRoomStopScan(void);
extern "C" int CaseRoomRead(char *, int);

typedef NS_ENUM(NSInteger, CasePage) {
    Hidden, Home, Name, Character, Create, Find, Address, Password, Waiting, Room, Disconnected, Respawn, Session
};

static constexpr bool CloseOnGameUpdate(bool alreadyPlaying, CasePage page) {
    return page==Respawn || (!alreadyPlaying && page!=Hidden);
}
static_assert(CloseOnGameUpdate(false,Room) && !CloseOnGameUpdate(true,Room),
              "Close the waiting room at launch and keep a reopened room visible.");

static NSDictionary *Request(NSDictionary *request) {
    uint64_t session = case_game_session();
    if (!session) return @{@"error": @"Сетевой модуль ещё загружается."};
    NSData *json = [NSJSONSerialization dataWithJSONObject:request options:0 error:nil];
    NSString *text = [[NSString alloc] initWithData:json encoding:NSUTF8StringEncoding];
    char *reply = case_net_call(session, text.UTF8String);
    if (!reply) return @{@"error": @"Нет ответа от сетевого модуля."};
    NSData *bytes = [NSData dataWithBytes:reply length:strlen(reply)];
    case_net_free(reply);
    id result = [NSJSONSerialization JSONObjectWithData:bytes options:0 error:nil];
    return [result isKindOfClass:NSDictionary.class] ? result : @{@"error": @"Некорректный ответ."};
}

static UIWindow *GameWindow(void) {
    if (@available(iOS 13.0, *)) {
        for (UIScene *scene in UIApplication.sharedApplication.connectedScenes) {
            if (![scene isKindOfClass:UIWindowScene.class] || scene.activationState == UISceneActivationStateBackground) continue;
            for (UIWindow *win in ((UIWindowScene *)scene).windows) if (win.isKeyWindow) return win;
        }
    }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    return UIApplication.sharedApplication.keyWindow;
#pragma clang diagnostic pop
}


@interface CaseLobby : NSObject <UITextFieldDelegate>
@end

@implementation CaseLobby {
    UIView *overlay;
    UIButton *skipIntro;
    UIStackView *list;
    UIScrollView *scroll;
    UILabel *notice;
    UITextField *first, *secret;
    NSString *fontName, *name, *address, *advert, *renderKey;
    UIImage *ordinary, *green;
    NSDictionary *state, *selectedRoom;
    NSArray<NSString *> *roomAddresses;
    CasePage page, previous, joinFrom;
    BOOL wasPlaying, browsing;
    CFTimeInterval nextPoll, stopBrowse;
    NSInteger appearance;
    UILabel *roomInfo, *diagnostics, *journal;
    UIButton *checkpoint;
    UIStackView *memberRows;
    NSMutableDictionary<NSString *,UILabel *> *memberLabels;
    NSString *playerKey;
    BOOL diagnosticPanel;
}
- (instancetype)init {
    if ((self = [super init])) {
        NSUserDefaults *prefs = NSUserDefaults.standardUserDefaults;
        name = [prefs stringForKey:@"coop.name"] ?: @"Игрок";
        address = [prefs stringForKey:@"coop.address"] ?: @"";
        appearance = [prefs integerForKey:@"coop.appearance"];
        if (appearance < 0 || appearance >= 4) appearance = 0;
        case_game_appearance((int)appearance);
        NSString *dir = [NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:@"CaseMenu"];
        ordinary = [UIImage imageWithContentsOfFile:[dir stringByAppendingPathComponent:@"menu.png"]];
        green = [UIImage imageWithContentsOfFile:[dir stringByAppendingPathComponent:@"action.png"]];
        NSURL *url = [NSURL fileURLWithPath:[dir stringByAppendingPathComponent:@"menu.ttf"]];
        if ([NSFileManager.defaultManager fileExistsAtPath:url.path]) {
            CTFontManagerRegisterFontsForURL((__bridge CFURLRef)url, kCTFontManagerScopeProcess, nullptr);
            NSArray *fonts = CFBridgingRelease(CTFontManagerCreateFontDescriptorsFromURL((__bridge CFURLRef)url));
            if (fonts.count) fontName = CFBridgingRelease(CTFontDescriptorCopyAttribute(
                (__bridge CTFontDescriptorRef)fonts.firstObject, kCTFontNameAttribute));
        }
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(keyboard:)
            name:UIKeyboardWillChangeFrameNotification object:nil];
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(keyboard:)
            name:UIKeyboardWillHideNotification object:nil];
    }
    return self;
}
- (void)keyboard:(NSNotification *)note {
    if (!scroll || !overlay.window) return;
    CGRect frame = [note.userInfo[UIKeyboardFrameEndUserInfoKey] CGRectValue];
    CGRect keyboard = [scroll convertRect:frame fromView:nil];
    CGRect covered = CGRectIntersection(scroll.bounds, keyboard);
    CGFloat height = CGRectIsNull(covered) ? 0 : covered.size.height;
    if ([note.name isEqual:UIKeyboardWillHideNotification]) height = 0;
    scroll.contentInset = UIEdgeInsetsMake(0, 0, height, 0);
    UITextField *field = first.isFirstResponder ? first : secret;
    if (height > 0 && field.isFirstResponder)
        [scroll scrollRectToVisible:[field convertRect:field.bounds toView:scroll] animated:NO];
}
- (UIFont *)font:(CGFloat)size {
    return (fontName ? [UIFont fontWithName:fontName size:size] : nil) ?: [UIFont systemFontOfSize:size weight:UIFontWeightSemibold];
}
- (BOOL)textFieldShouldReturn:(UITextField *)field { [field resignFirstResponder]; return YES; }
- (void)close {
    if (browsing) { CaseRoomStopScan(); browsing = NO; }
    [overlay endEditing:YES];
    [overlay removeFromSuperview];
    page = Hidden; overlay = nil; scroll = nil; list = nil; first = secret = nil;
}
- (void)open {
    if (page != Hidden) return;
    state = Request(@{@"op":@"state", @"brief":@YES})[@"state"] ?: @{};
    [self show:[state[@"started"] boolValue] && case_game_station_attached() ? Session : [state[@"connected"] boolValue] ? Room : Home];
}
- (void)label:(NSString *)text {
    UILabel *label = [UILabel new]; label.text = text; label.textColor = UIColor.whiteColor;
    label.font = [self font:16]; label.textAlignment = NSTextAlignmentCenter; label.numberOfLines = 0;
    [list addArrangedSubview:label];
}
- (UIButton *)styledButton:(NSString *)text accent:(BOOL)accent action:(void (^)(void))action {
    UIButton *b = [UIButton buttonWithType:UIButtonTypeCustom];
    b.titleLabel.font = [self font:20]; b.titleLabel.adjustsFontSizeToFitWidth = YES;
    [b setTitle:text forState:UIControlStateNormal]; [b setTitleColor:UIColor.whiteColor forState:UIControlStateNormal];
    UIImage *image = accent ? green : ordinary;
    if (image) {
        if (!accent) image = [image imageWithRenderingMode:UIImageRenderingModeAlwaysTemplate];
        [b setBackgroundImage:image forState:UIControlStateNormal];
        b.tintColor = [UIColor colorWithWhite:.39 alpha:1];
    } else b.backgroundColor = accent ? [UIColor colorWithRed:.20 green:.33 blue:.18 alpha:1] : [UIColor colorWithWhite:.28 alpha:1];
    b.titleLabel.lineBreakMode = NSLineBreakByTruncatingTail;
    b.accessibilityLabel = text;
    [b addAction:[UIAction actionWithHandler:^(UIAction *_) { action(); }] forControlEvents:UIControlEventTouchUpInside];
    return b;
}
- (UIButton *)button:(NSString *)text accent:(BOOL)accent action:(void (^)(void))action {
    UIButton *b = [self styledButton:text accent:accent action:action];
    [b.heightAnchor constraintEqualToConstant:44].active = YES;
    [list addArrangedSubview:b];
    return b;
}
- (void)updateIntroButton:(BOOL)visible {
    if (!visible) {
        [skipIntro removeFromSuperview];
        skipIntro = nil;
        return;
    }
    if (skipIntro) return;
    UIWindow *window = GameWindow();
    if (!window) return;
    skipIntro = [self styledButton:@"Пропустить" accent:NO action:^{ case_game_skip_intro(); }];
    skipIntro.translatesAutoresizingMaskIntoConstraints = NO;
    [window addSubview:skipIntro];
    UILayoutGuide *safe = window.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[
        [skipIntro.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-16],
        [skipIntro.bottomAnchor constraintEqualToAnchor:safe.bottomAnchor constant:-12],
        [skipIntro.widthAnchor constraintEqualToConstant:148],
        [skipIntro.heightAnchor constraintEqualToConstant:44]
    ]];
}
- (UITextField *)field:(NSString *)value hint:(NSString *)hint secret:(BOOL)secure {
    UITextField *f = [UITextField new];
    f.text = value; f.secureTextEntry = secure; f.delegate = self; f.font = [self font:19];
    f.textColor = UIColor.whiteColor; f.backgroundColor = [UIColor colorWithWhite:.14 alpha:1];
    f.attributedPlaceholder = [[NSAttributedString alloc] initWithString:hint attributes:
        @{NSForegroundColorAttributeName:[UIColor colorWithWhite:.72 alpha:1]}];
    f.autocorrectionType=UITextAutocorrectionTypeNo; f.autocapitalizationType=UITextAutocapitalizationTypeNone;
    f.returnKeyType=UIReturnKeyDone; f.accessibilityLabel=hint;
    f.leftView=[[UIView alloc] initWithFrame:CGRectMake(0,0,11,1)]; f.leftViewMode=UITextFieldViewModeAlways;
    [f.heightAnchor constraintEqualToConstant:41].active=YES; [list addArrangedSubview:f];
    return f;
}
- (UILabel *)sessionLabelIn:(UIStackView *)stack {
    UILabel *v=[UILabel new];v.numberOfLines=0;v.textColor=UIColor.whiteColor;v.font=[self font:15];
    [stack addArrangedSubview:v];return v;
}
- (void)confirm:(NSString *)message action:(void (^)(void))action {
    NSString *roomID=state[@"roomId"];
    UIViewController *vc=GameWindow().rootViewController;
    while(vc.presentedViewController)vc=vc.presentedViewController;
    UIAlertController *confirm=[UIAlertController alertControllerWithTitle:message message:nil preferredStyle:UIAlertControllerStyleAlert];
    [confirm addAction:[UIAlertAction actionWithTitle:@"Отмена" style:UIAlertActionStyleCancel handler:nil]];
    [confirm addAction:[UIAlertAction actionWithTitle:@"Подтвердить" style:UIAlertActionStyleDefault handler:^(UIAlertAction *_) {
        if(page==Session && [roomID isEqual:state[@"roomId"]])action();
    }]];
    [vc presentViewController:confirm animated:YES completion:nil];
}
- (void)sessionControls {
    playerKey=nil;memberLabels=[NSMutableDictionary dictionary];
    roomInfo=[self sessionLabelIn:list];
    roomInfo.text=@"Ожидаем данные ведущего…";
    memberRows=[UIStackView new];memberRows.axis=UILayoutConstraintAxisVertical;memberRows.spacing=5;
    [list addArrangedSubview:memberRows];
    [self button:@"Вернуться в игру" accent:YES action:^{[self close];}];
    BOOL host=[state[@"host"] boolValue];
    checkpoint=[self button:host?@"Загрузить общую контрольную точку":@"Вернуться на безопасную точку" accent:NO action:^{
        void (^recover)(void)=^{case_game_pause_recover();[self close];};
        if(host)[self confirm:@"Вернуть всех игроков к контрольной точке?" action:recover];else recover();
    }];
    checkpoint.enabled=!host||case_game_has_checkpoint();checkpoint.alpha=checkpoint.enabled?1:.45;
    [self button:@"Сетевая диагностика" accent:NO action:^{diagnosticPanel=!diagnosticPanel;diagnostics.hidden=!diagnosticPanel;}];
    diagnostics=[self sessionLabelIn:list];diagnostics.hidden=!diagnosticPanel;
    [self label:@"Журнал комнаты"];journal=[self sessionLabelIn:list];
    [self button:@"Выйти из комнаты" accent:NO action:^{[self confirm:@"Выйти из текущей комнаты?" action:^{[self back];}];}];
    [self refreshSession];
}
static NSString *PanelNumber(id n,NSString *unit) {
    return [n isKindOfClass:NSNumber.class]?[NSString stringWithFormat:@"%.0f%@",[n doubleValue],unit]:@"—";
}
static NSString *PanelPercent(NSDictionary *sample, NSString *key) {
    NSNumber *n=sample[key];
    return [n isKindOfClass:NSNumber.class]?[NSString stringWithFormat:@"%.2f%%",n.doubleValue]:@"—";
}
- (void)refreshSession {
    NSDictionary *response=Request(@{@"op":@"panel"});
    NSDictionary *v=response[@"panel"];
    if(![v isKindOfClass:NSDictionary.class])return;
    NSArray *rows=v[@"players"];
    BOOL host=[state[@"host"] boolValue];NSInteger count=0;
    NSMutableString *key=[NSMutableString string];
    for(NSDictionary *p in rows){
        BOOL online=![p[@"status"] isEqual:@"offline"];if(online)count++;
        [key appendFormat:@"%@|%@|%d,",p[@"id"],p[@"look"],online];
    }
    NSInteger sec=[v[@"seconds"] integerValue];
    NSString *roomAddress=v[@"hostAddress"];
    if(!roomAddress.length && host)roomAddress=CaseRoomAddresses().firstObject;
    roomInfo.text=[NSString stringWithFormat:@"%@  ·  Игроки: %ld  ·  %ld мин %ld с\n%@:%@  ·  Протокол %@",state[@"room"],(long)count,(long)(sec/60),(long)(sec%60),roomAddress?:@"—",v[@"port"],v[@"protocol"]];
    BOOL rebuild=![key isEqual:playerKey];
    if(rebuild){
        playerKey=[key copy];
        for(UIView *child in memberRows.arrangedSubviews.copy)[child removeFromSuperview];
        [memberLabels removeAllObjects];
    }
    NSDictionary *states=@{@"joining":@"Входит",@"offline":@"Вне сети",@"alive":@"Жив",@"dead":@"Погиб",@"respawning":@"Возрождается"};
    for(NSDictionary *p in rows){
        NSString *ident=p[@"id"],*memberName=p[@"name"],*status=p[@"status"];
        if(rebuild){
            UIStackView *row=[UIStackView new];row.axis=UILayoutConstraintAxisHorizontal;row.alignment=UIStackViewAlignmentCenter;row.spacing=6;
            [memberRows addArrangedSubview:row];
            NSInteger look=[p[@"look"] integerValue];
            if(look>=0&&look<4){
                NSString *file=[NSString stringWithFormat:@"CaseMenu/portrait-%ld.png",(long)look];
                UIImageView *portrait=[[UIImageView alloc] initWithImage:[UIImage imageWithContentsOfFile:[NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:file]]];
                [portrait.widthAnchor constraintEqualToConstant:44].active=YES;[portrait.heightAnchor constraintEqualToConstant:44].active=YES;
                [row addArrangedSubview:portrait];
            }
            UILabel *caption=[self sessionLabelIn:row];memberLabels[ident]=caption;
            if(host&&![p[@"host"] boolValue]&&![status isEqual:@"offline"]){
                UIButton *kick=[self styledButton:@"Исключить" accent:NO action:^{
                    [self confirm:[NSString stringWithFormat:@"Исключить %@ из комнаты?",memberName] action:^{
                        NSDictionary *r=Request(@{@"op":@"kick",@"player":ident});if(![r[@"ok"] boolValue])notice.text=r[@"error"];
                    }];
                }];
                [kick.widthAnchor constraintEqualToConstant:95].active=YES;[kick.heightAnchor constraintEqualToConstant:36].active=YES;
                [row addArrangedSubview:kick];
            }
        }
        NSString *quality=@"";
        if([p[@"pingMs"] isKindOfClass:NSNumber.class]){
            double ping=[p[@"pingMs"] doubleValue];quality=ping<100?@" · хорошая связь":ping<220?@" · средняя связь":@" · высокая задержка";
        }
        if([p[@"udpProbeLossPercent"] isKindOfClass:NSNumber.class])quality=[quality stringByAppendingFormat:@" · потери проб UDP %@",PanelPercent(p,@"udpProbeLossPercent")];
        if([p[@"tcpRetryPercent"] isKindOfClass:NSNumber.class])quality=[quality stringByAppendingFormat:@" · повторы TCP %@",PanelPercent(p,@"tcpRetryPercent")];
        memberLabels[ident].text=[NSString stringWithFormat:@"%@%@%@\n%@ · смертей %@ · %@%@",memberName,[p[@"host"] boolValue]?@" · ведущий":@"",[ident isEqual:state[@"localId"]]?@" · вы":@"",states[status]?:@"Входит",p[@"deaths"],PanelNumber(p[@"pingMs"],@" мс"),quality];
    }
    NSDictionary *m=response[@"metrics"];
    BOOL hasRTT=[m[@"rttSamples"] unsignedLongLongValue]>0;
    checkpoint.enabled=!host||case_game_has_checkpoint();checkpoint.alpha=checkpoint.enabled?1:.45;
    diagnostics.text=[NSString stringWithFormat:@"FPS %@ · Тики %@\nPing %@ · Jitter %@\nПотери проб UDP: %@ (ответов %@ из %@)\nПовторно отправлено TCP: %@ (%@ сегм.)\nРасхождения целей: %@ · объектов на этом клиенте: %@",PanelNumber(response[@"fps"],@""),PanelNumber(response[@"tickHz"],@" Гц"),PanelNumber(hasRTT?m[@"rttMs"]:nil,@" мс"),PanelNumber(hasRTT?m[@"rttJitterMs"]:nil,@" мс"),PanelPercent(m,@"udpProbeLossPercent"),PanelNumber(m[@"udpReplies"],@""),PanelNumber(m[@"udpProbes"],@""),PanelPercent(m,@"tcpRetryPercent"),PanelNumber(m[@"tcpRetransmissions"],@""),v[@"objectiveDifferences"],PanelNumber(response[@"localWorldDifferences"],@"")];
    NSMutableArray *events=[NSMutableArray array];
    for(NSDictionary *e in [v[@"events"] reverseObjectEnumerator]){
        NSInteger t=[e[@"seconds"] integerValue];[events addObject:[NSString stringWithFormat:@"%ld:%02ld  %@",(long)(t/60),(long)(t%60),e[@"text"]]];
    }
    journal.text=[events componentsJoinedByString:@"\n"];
}

- (void)show:(CasePage)next {
    if (page == Find && next != Find && browsing) { CaseRoomStopScan(); browsing=NO; }
    UIWindow *win=GameWindow(); if (!win) return;
    [overlay endEditing:YES]; [overlay removeFromSuperview];
    overlay=[UIView new]; overlay.frame=win.bounds; overlay.autoresizingMask=UIViewAutoresizingFlexibleWidth|UIViewAutoresizingFlexibleHeight;
    overlay.backgroundColor=[UIColor colorWithWhite:.014 alpha:.96]; overlay.accessibilityViewIsModal=YES;
    [win addSubview:overlay]; page=next; first=secret=nil;
    UILayoutGuide *safe=overlay.safeAreaLayoutGuide;
    UILabel *title=[UILabel new]; title.translatesAutoresizingMaskIntoConstraints=NO; title.textAlignment=NSTextAlignmentCenter;
    title.textColor=UIColor.whiteColor; title.font=[self font:30]; title.adjustsFontSizeToFitWidth=YES;
    [overlay addSubview:title];
    scroll=[UIScrollView new]; scroll.translatesAutoresizingMaskIntoConstraints=NO; [overlay addSubview:scroll];
    list=[UIStackView new]; list.spacing=7; list.axis=UILayoutConstraintAxisVertical; list.translatesAutoresizingMaskIntoConstraints=NO; [scroll addSubview:list];
    notice=[UILabel new]; notice.font=[self font:15]; notice.numberOfLines=2; notice.textColor=[UIColor colorWithWhite:.88 alpha:1];
    notice.textAlignment=NSTextAlignmentCenter; notice.translatesAutoresizingMaskIntoConstraints=NO; [overlay addSubview:notice];
    [NSLayoutConstraint activateConstraints:@[
        [title.topAnchor constraintEqualToAnchor:safe.topAnchor constant:6], [title.heightAnchor constraintEqualToConstant:39],
        [title.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:16], [title.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-16],
        [notice.bottomAnchor constraintEqualToAnchor:safe.bottomAnchor constant:-2], [notice.heightAnchor constraintEqualToConstant:29],
        [notice.leadingAnchor constraintEqualToAnchor:title.leadingAnchor], [notice.trailingAnchor constraintEqualToAnchor:title.trailingAnchor],
        [scroll.topAnchor constraintEqualToAnchor:title.bottomAnchor constant:5], [scroll.bottomAnchor constraintEqualToAnchor:notice.topAnchor constant:-3],
        [scroll.centerXAnchor constraintEqualToAnchor:safe.centerXAnchor], [scroll.widthAnchor constraintLessThanOrEqualToConstant:455],
        [scroll.widthAnchor constraintLessThanOrEqualToAnchor:safe.widthAnchor multiplier:.9],
        [list.topAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.topAnchor], [list.bottomAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.bottomAnchor],
        [list.leadingAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.leadingAnchor], [list.trailingAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.trailingAnchor],
        [list.widthAnchor constraintEqualToAnchor:scroll.frameLayoutGuide.widthAnchor]]];
    NSLayoutConstraint *w=[scroll.widthAnchor constraintEqualToConstant:455]; w.priority=UILayoutPriorityDefaultHigh; w.active=YES;
    renderKey=[self stateKey];
    switch (page) {
        case Session: title.text=@"Мультиплеер";[self sessionControls];break;
        case Home: {
            title.text=@"Мультиплеер";
            [self button:@"Создать игру" accent:YES action:^{ [self show:Create]; }];
            [self button:@"Найти игру" accent:NO action:^{ [self scan]; }];
            [self button:@"Подключиться по IP" accent:NO action:^{ [self show:Address]; }];
            [self button:@"Имя игрока" accent:NO action:^{ [self show:Name]; }];
            [self button:@"Персонаж" accent:NO action:^{ previous=Home; [self show:Character]; }]; break; }
        case Name: {
            title.text=@"Имя игрока"; first=[self field:name hint:@"Введите имя" secret:NO];
            [self button:@"Сохранить" accent:YES action:^{
                NSString *n=[first.text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
                if (!n.length || n.length>32 || [n rangeOfCharacterFromSet:NSCharacterSet.controlCharacterSet].location!=NSNotFound)
                    { notice.text=@"Введите имя длиной от 1 до 32 знаков."; return; }
                name=n; [NSUserDefaults.standardUserDefaults setObject:n forKey:@"coop.name"]; [self show:Home];
            }]; break; }
        case Character: {
            title.text=@"Выбор персонажа"; NSArray *names=@[@"Оперативник",@"Сотрудница охраны",@"Инспектор",@"Следователь"];
            [self label:[@"Выбран персонаж: " stringByAppendingString:names[appearance]]];
            for (NSInteger i=0;i<4;i++) { [self button:names[i] accent:appearance==i action:^{
                appearance=i; case_game_appearance((int)i);
                [NSUserDefaults.standardUserDefaults setInteger:i forKey:@"coop.appearance"]; [self show:previous];
            }]; }
            break;
        }
        case Create: {
            title.text=@"Создать игру"; [self label:@"Название комнаты"];
            first=[self field:[@"Комната " stringByAppendingString:name] hint:@"Название комнаты" secret:NO];
            secret=[self field:@"" hint:@"Пароль (необязательно)" secret:YES];
            [self button:@"Создать" accent:YES action:^{ [self perform:@{@"op":@"host",@"name":name,@"room":first.text ?: @"",@"password":secret.text ?: @""} next:Room]; }]; break; }
        case Address: {
            title.text=@"Подключиться по IP";
            first=[self field:address hint:@"IPv4-адрес или адрес:порт" secret:NO];
            first.keyboardType=UIKeyboardTypeNumbersAndPunctuation; secret=[self field:@"" hint:@"Пароль комнаты" secret:YES];
            [self button:@"Подключиться" accent:YES action:^{ [self joinAddress]; }]; break; }
        case Password: {
            title.text=selectedRoom[@"name"]; secret=[self field:@"" hint:@"Пароль комнаты" secret:YES];
            [self button:@"Подключиться" accent:YES action:^{ [self join:selectedRoom secret:secret.text ?: @""]; }]; break; }
        case Find: {
            title.text=@"Найти игру";
            if (![state[@"rooms"] count]) [self label:browsing ? @"Поиск в локальной сети…" : @"Комнаты не найдены. Проверьте сеть Wi-Fi."];
            for (NSDictionary *r in state[@"rooms"]) {
                NSString *label=[NSString stringWithFormat:@"%@   ·   %@ игроков%@%@",r[@"name"],r[@"players"],
                    [r[@"started"] boolValue] ? @"   ·   в игре" : @"",
                    [r[@"locked"] boolValue] ? @"   ·   Пароль" : @""];
                [self button:label accent:NO action:^{selectedRoom=r;if ([r[@"locked"] boolValue]) [self show:Password];else [self join:r secret:@""]; }];
            }
            [self button:@"Обновить" accent:YES action:^{ [self scan]; }]; break; }
        case Waiting: {
            title.text=@"Подключение"; [self label:state[@"status"] ?: @"Ожидание хоста…"]; break; }
        case Room: {
            title.text=state[@"room"] ?: @"Комната";
            for (NSDictionary *p in state[@"players"]) {
                NSString *who=[p[@"id"] isEqual:state[@"localId"]] ? @"  ·  Вы" : @"";
                [self label:[NSString stringWithFormat:@"%@%@%@",p[@"name"],who,[p[@"online"] boolValue] ? @"" : @"  ·  Не в сети"]];
            }
            if ([state[@"host"] boolValue]) {
                for (NSString *line in roomAddresses ?: CaseRoomAddresses()) [self label:line];
                [self label:[NSString stringWithFormat:@"Порт: %@",state[@"port"]]];
            }
            if ([state[@"started"] boolValue]) {
                if (case_game_station_attached()) {
                    [self button:@"Вернуться в игру" accent:YES action:^{ [self close]; }];
                } else {
                    [self button:@"Войти в участок" accent:YES action:^{ case_game_retry_launch(); [self close]; }];
                }
            } else if ([state[@"host"] boolValue]) {
                [self button:@"Начать игру" accent:YES action:^{ NSDictionary *r=Request(@{@"op":@"start"});if (r[@"error"]) notice.text=r[@"error"];else {wasPlaying=YES; [self close];} }];
            } else [self label:@"Ожидание запуска игры хостом"];
            [self button:@"Персонаж" accent:NO action:^{previous=Room;[self show:Character];}]; break; }
        case Disconnected: {
            title.text=@"Нет соединения"; [self label:state[@"status"] ?: @"Связь с хостом потеряна."];
            if(![state[@"status"] isEqual:@"Ведущий исключил вас из этой комнаты"])
                [self button:@"Подключиться снова" accent:YES action:^{[self perform:@{@"op":@"reconnect"} next:Waiting];}];
            break; }
        case Respawn: {
            title.text=@"Вы погибли";
            [self button:@"Возродиться" accent:YES action:^{case_game_respawn();}]; break;
        } case Hidden: return;
    }
    if (page!=Respawn && page!=Session)
        [self button:page==Room || page==Disconnected ? @"Выйти из комнаты" : @"Назад" accent:NO action:^{[self back];}];
}
- (void)perform:(NSDictionary *)request next:(CasePage)next {
    NSDictionary *r=Request(request);
    if (r[@"error"] || ![r[@"ok"] boolValue]) { notice.text=r[@"error"] ?: @"Не удалось выполнить действие."; return; }
    state=r[@"state"] ?: state; [self show:next]; nextPoll=0;
}
- (void)join:(NSDictionary *)r secret:(NSString *)password {
    joinFrom=page;
    [self perform:@{@"op":@"join",@"address":r[@"address"],@"port":r[@"port"],@"name":name,@"password":password} next:Waiting];
}
- (void)joinAddress {
    NSString *raw=[first.text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    NSArray *parts=[raw componentsSeparatedByString:@":"];
    struct in_addr ip; NSInteger port=47772;
    if (parts.count==2) {
        NSString *p=parts[1]; port=p.integerValue;
        if (!p.length || [p rangeOfCharacterFromSet:NSCharacterSet.decimalDigitCharacterSet.invertedSet].location!=NSNotFound) port=0;
    }
    if (parts.count>2 || inet_pton(AF_INET,[parts[0] UTF8String],&ip)!=1 || port<1 || port>65535) {notice.text=@"Введите IPv4-адрес и порт от 1 до 65535.";return;}
    address=raw; [NSUserDefaults.standardUserDefaults setObject:address forKey:@"coop.address"];
    [self join:@{@"address":parts[0],@"port":@(port)} secret:secret.text ?: @""];
}
- (void)back {
    if (page==Waiting || page==Room || page==Disconnected || page==Session) {
        Request(@{@"op":@"leave"}); wasPlaying=NO;
        [self show:page==Waiting && (joinFrom==Address || joinFrom==Password) ? joinFrom : Home];
    } else if (page==Character) [self show:previous];
    else if (page==Password) [self scan];
    else if (page==Home) [self close];
    else [self show:Home];
}
- (void)scan {
    NSDictionary *r=Request(@{@"op":@"discover"}); state=r[@"state"] ?: state;
    CaseRoomScan(); browsing=YES; stopBrowse=CACurrentMediaTime()+8; [self show:Find];
    if (r[@"error"]) notice.text=r[@"error"];
}
- (NSString *)stateKey {
    return [NSString stringWithFormat:@"%@|%@|%@|%@|%@|%@|%@|%d",state[@"room"],state[@"players"],state[@"rooms"],state[@"status"],state[@"connected"],state[@"started"],roomAddresses,case_game_station_attached()];
}
- (void)poll {
    if (!case_game_session()) return;
    if (browsing) {
        char storage[1024]; int n;
        while ((n=CaseRoomRead(storage,sizeof storage))>0) {
            NSString *row=[[NSString alloc] initWithBytes:storage length:n encoding:NSUTF8StringEncoding];
            NSArray *f=[row componentsSeparatedByString:@"|"]; if (f.count!=7 || ![f[2] isEqual:@"1"]) continue;
            NSData *bytes=[[NSData alloc] initWithBase64EncodedString:f[6] options:0];
            NSString *room=bytes ? [[NSString alloc] initWithData:bytes encoding:NSUTF8StringEncoding] : nil;
            if (room.length) Request(@{@"op":@"reportRoom",@"address":f[0],@"port":@([f[1] integerValue]),@"room":room,
                @"players":@([f[3] integerValue]),@"started":@([f[4] boolValue]),@"locked":@([f[5] boolValue])});
        }
        if (CACurrentMediaTime()>=stopBrowse) { CaseRoomStopScan(); browsing=NO; if(page==Find) [self show:Find]; }
    }
    if (CACurrentMediaTime()<nextPoll) return;
    nextPoll=CACurrentMediaTime()+.5;
    NSDictionary *r=Request(@{@"op":@"state",@"brief":@YES}); if(!r[@"state"]) return;
    state=r[@"state"]; BOOL connected=[state[@"connected"] boolValue], playing=[state[@"started"] boolValue];
    [self updateIntroButton:playing && page==Hidden && [state[@"host"] boolValue] && case_game_can_skip_intro()];
    roomAddresses=page==Room && [state[@"host"] boolValue] ? CaseRoomAddresses() : nil;
    NSString *published=nil; int port=0;
    if ([state[@"host"] boolValue] && connected) {
        NSInteger online=0; for (NSDictionary *p in state[@"players"]) if ([p[@"online"] boolValue]) online++;
        NSString *encoded=[[state[@"room"] dataUsingEncoding:NSUTF8StringEncoding] base64EncodedStringWithOptions:0];
        published=[NSString stringWithFormat:@"1|%ld|%d|%d|%@",(long)online,playing,[state[@"locked"] boolValue],encoded]; port=[state[@"port"] intValue];
    }
    if (published!=advert && ![published isEqual:advert]) { advert=published; CaseRoomPublish(port,published.UTF8String ?: ""); }
    if (playing) {
        BOOL closePage=CloseOnGameUpdate(wasPlaying,page);
        wasPlaying=YES;
        if (case_game_needs_respawn()) { if (page!=Respawn) [self show:Respawn]; }
        else if (closePage) [self close];
        else if(page==Session)[self refreshSession];
        else if (page==Room && ![renderKey isEqual:[self stateKey]]) [self show:Room];
        return;
    }
    if (!connected && wasPlaying && ![state[@"connecting"] boolValue]) {
        if ([state[@"localId"] length]) { if(page!=Disconnected) [self show:Disconnected]; }
        else { wasPlaying=NO; if(page==Respawn) [self close]; }
        return;
    }
    if (page==Waiting && connected) [self show:Room];
    else if (page==Waiting && ![state[@"connecting"] boolValue]) {
        NSString *error=state[@"status"];
        [self show:joinFrom==Find || joinFrom==Password || joinFrom==Address ? joinFrom : Disconnected];
        notice.text=error;
    }
    else if (page==Room && !connected) [self show:Disconnected];
    else if ((page==Find || page==Waiting || page==Room) && ![renderKey isEqual:[self stateKey]]) [self show:page];
}
@end

static CaseLobby *Lobby(void) { static CaseLobby *lobby; if (!lobby) lobby=[CaseLobby new]; return lobby; }
void CaseOpenLobby(void) { [Lobby() open]; }
void CasePollLobby(void) { [Lobby() poll]; }
