#include "IosGameControls.h"

@interface OpenLocoPassthroughView : UIView
@end
@implementation OpenLocoPassthroughView
- (BOOL)pointInside:(CGPoint)point withEvent:(UIEvent*)event
{
    for (UIView* child in self.subviews)
    {
        if (!child.hidden && child.alpha > 0 && [child pointInside:[self convertPoint:point toView:child] withEvent:event])
        {
            return YES;
        }
    }
    return NO;
}
@end

@interface OpenLocoGameControls ()
@property (nonatomic, strong) UIScrollView* panel;
@property (nonatomic, strong) UIStackView* stack;
@property (nonatomic, strong) UIButton* handle;
@property (nonatomic, strong) UIButton* mode;
@property (nonatomic) BOOL expanded;
@property (nonatomic) CGPoint panelCenter;
@end

@implementation OpenLocoGameControls
- (void)loadView
{
    self.view = [OpenLocoPassthroughView new];
    self.view.backgroundColor = UIColor.clearColor;
}
- (void)viewDidLoad
{
    [super viewDidLoad];
    self.panel = [UIScrollView new];
    self.panel.backgroundColor = [UIColor colorWithWhite:0.08 alpha:0.94];
    self.panel.layer.cornerRadius = 12;
    [self.view addSubview:self.panel];
    self.stack = [UIStackView new];
    self.stack.axis = UILayoutConstraintAxisVertical;
    self.stack.spacing = 4;
    self.stack.translatesAutoresizingMaskIntoConstraints = NO;
    [self.panel addSubview:self.stack];
    [NSLayoutConstraint activateConstraints:@[
        [self.stack.leadingAnchor constraintEqualToAnchor:self.panel.contentLayoutGuide.leadingAnchor
                                                 constant:6],
        [self.stack.trailingAnchor constraintEqualToAnchor:self.panel.contentLayoutGuide.trailingAnchor
                                                  constant:-6],
        [self.stack.topAnchor constraintEqualToAnchor:self.panel.contentLayoutGuide.topAnchor
                                             constant:4],
        [self.stack.bottomAnchor constraintEqualToAnchor:self.panel.contentLayoutGuide.bottomAnchor
                                                constant:-4],
        [self.stack.widthAnchor constraintEqualToAnchor:self.panel.frameLayoutGuide.widthAnchor
                                               constant:-12],
    ]];
    self.handle = [self addButton:@"Controls ▸" action:@"expand"];
    [self.handle addGestureRecognizer:[[UIPanGestureRecognizer alloc] initWithTarget:self action:@selector(movePanel:)]];
    self.mode = [self addButton:@"Mode: tap / build" action:@"mode"];
    [self addButton:@"Cancel / Escape" action:@"cancel"];
    [self addButton:@"Zoom in" action:@"zoom-in"];
    [self addButton:@"Zoom out" action:@"zoom-out"];
    [self addButton:@"Show / hide keyboard" action:@"keyboard"];
    [self addButton:@"Pause / resume" action:@"pause"];
    [self updatePanel];
}
- (UIButton*)addButton:(NSString*)title action:(NSString*)action
{
    UIButton* button = [UIButton buttonWithType:UIButtonTypeSystem];
    button.configuration = [UIButtonConfiguration tintedButtonConfiguration];
    [button setTitle:title forState:UIControlStateNormal];
    button.accessibilityIdentifier = [@"game." stringByAppendingString:action];
    __weak OpenLocoGameControls* weakSelf = self;
    [button addAction:[UIAction actionWithHandler:^(UIAction*) {
                [weakSelf perform:action];
            }]
        forControlEvents:UIControlEventTouchUpInside];
    [self.stack addArrangedSubview:button];
    NSLayoutConstraint* height = [button.heightAnchor constraintGreaterThanOrEqualToConstant:44];
    height.priority = UILayoutPriorityDefaultHigh;
    height.active = YES;
    return button;
}
- (void)perform:(NSString*)action
{
    if ([action isEqualToString:@"expand"])
    {
        self.expanded = !self.expanded;
        [self updatePanel];
    }
    else if ([action isEqualToString:@"mode"])
    {
        self.panMode = !self.panMode;
        [self.mode setTitle:self.panMode ? @"Mode: pan / right-click" : @"Mode: tap / build" forState:UIControlStateNormal];
    }
    else if (self.onAction != nil)
    {
        self.onAction(action);
    }
}
- (void)updatePanel
{
    [self.handle setTitle:self.expanded ? @"Controls ▾ (drag me)" : @"Controls ▸" forState:UIControlStateNormal];
    for (UIView* child in self.stack.arrangedSubviews)
    {
        child.hidden = child != self.handle && !self.expanded;
    }
    [self.view setNeedsLayout];
}
- (void)viewDidLayoutSubviews
{
    [super viewDidLayoutSubviews];
    CGRect safe = UIEdgeInsetsInsetRect(self.view.bounds, self.view.safeAreaInsets);
    CGFloat width = self.expanded ? 200 : 112;
    width = MIN(width, MAX(44, safe.size.width - 16));
    CGFloat height = self.expanded ? MIN(356, MAX(44, safe.size.height - 16)) : 52;
    CGPoint center = self.panelCenter;
    if (CGPointEqualToPoint(center, CGPointZero))
    {
        center = CGPointMake(CGRectGetMaxX(safe) - width / 2 - 8, CGRectGetMidY(safe));
    }
    center.x = MAX(CGRectGetMinX(safe) + width / 2, MIN(center.x, CGRectGetMaxX(safe) - width / 2));
    center.y = MAX(CGRectGetMinY(safe) + height / 2, MIN(center.y, CGRectGetMaxY(safe) - height / 2));
    self.panel.frame = CGRectMake(center.x - width / 2, center.y - height / 2, width, height);
}
- (void)movePanel:(UIPanGestureRecognizer*)gesture
{
    CGPoint offset = [gesture translationInView:self.view];
    self.panelCenter = CGPointMake(self.panel.center.x + offset.x, self.panel.center.y + offset.y);
    [gesture setTranslation:CGPointZero inView:self.view];
    [self.view setNeedsLayout];
}
@end
