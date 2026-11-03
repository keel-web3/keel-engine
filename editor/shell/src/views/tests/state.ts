import { state } from 'weft'

// Shared by the three test panels, which can sit in different windows.
export const rung = state(2) // Scenarios
export const row = state(0)
export const step = state(3) // the failing step
export const runs = state('14 of 2,431 tests touch your last change')
