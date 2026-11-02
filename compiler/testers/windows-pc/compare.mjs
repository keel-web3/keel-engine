// The PC's run against this Mac's, with the iOS Simulator's compare: each checkpoint, the last digest and every snapshot, against the source run natively here.
// KEEL_DESKTOP_BUILD is the tree the builder kept, as KEEL_IOS_BUILD is there.
if (process.env.KEEL_DESKTOP_BUILD) process.env.KEEL_IOS_BUILD = process.env.KEEL_DESKTOP_BUILD
await import('../ios-simulator/compare.mjs')
