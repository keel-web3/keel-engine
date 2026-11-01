// keel/vehicle: stepVehicle over the part, on FLAT only. Ground callbacks, a damage condition and anything unusual stay in JavaScript.
export const overrides = (kp, js) => {
  const x = kp.x;
  const sizes = {};
  ["spec", "car", "input", "atCar", "atInput", "atDt", "atCorners", "atCount", "atContacts", "gears", "corners"].forEach((name, i) => { sizes[name] = x.kp_vehicle_layout(i); });
  const SPEC_FIELDS = 39;
  let io = null;
  const view = () => {
    if (!io || io.buffer !== x.memory.buffer) io = new Float64Array(x.memory.buffer, x.kp_vehicle_io(), 4096);
    return io;
  };
  const DRIVE = { fwd: 0, rwd: 1, awd: 2 };
  const canTake = (car, input, ground) => {
    if ((ground !== undefined && ground !== js.FLAT) || car.condition) return false;
    const s = car.spec;
    if (DRIVE[s.drivetrain] === undefined || s.gears.length > sizes.gears) return false;
    if (s.bodyContacts && s.bodyContacts.length > sizes.corners) return false;
    return typeof input.throttle === "number" && typeof input.brake === "number" && typeof input.steer === "number" && typeof input.handbrake === "number";
  };
  const writeSpec = (b, s) => {
    let i = 0;
    b[i++] = s.mass; b[i++] = s.width; b[i++] = s.height; b[i++] = s.length; b[i++] = s.comHeight; b[i++] = s.frontAxle; b[i++] = s.rearAxle; b[i++] = s.halfTrack; b[i++] = s.wheelRadius;
    b[i++] = s.wheelWidth ?? 0.22; b[i++] = s.crushBelt ?? s.height * 0.6 - s.comHeight;
    b[i++] = s.springLength; b[i++] = s.springRate; b[i++] = s.damping; b[i++] = s.antiRoll; b[i++] = s.grip; b[i++] = s.rearGrip; b[i++] = s.peakAngle; b[i++] = s.peakRatio;
    b[i++] = s.power; b[i++] = s.peakRpm; b[i++] = s.idleRpm; b[i++] = s.redline; b[i++] = s.reverse; b[i++] = s.finalDrive; b[i++] = DRIVE[s.drivetrain]; b[i++] = s.diffLock;
    b[i++] = s.brakeBias; b[i++] = s.brakeTorque; b[i++] = s.abs ? 1 : 0; b[i++] = s.handbrakeTorque;
    b[i++] = s.steerLock; b[i++] = s.steerRate; b[i++] = s.steerFade ?? 70; b[i++] = s.loadSens ?? 0.15; b[i++] = s.drag; b[i++] = s.downforce;
    b[i++] = s.gears.length; b[i++] = s.bodyContacts ? s.bodyContacts.length : -1;
    for (let k = 0; k < s.gears.length; k += 1) b[SPEC_FIELDS + k] = s.gears[k];
    if (s.bodyContacts) {
      let at = sizes.atCorners;
      for (const p of s.bodyContacts) { b[at++] = p[0]; b[at++] = p[1]; b[at++] = p[2]; }
    }
  };
  const writeCar = (b, car) => {
    let i = sizes.atCar;
    b[i++] = car.p[0]; b[i++] = car.p[1]; b[i++] = car.p[2];
    b[i++] = car.q[0]; b[i++] = car.q[1]; b[i++] = car.q[2]; b[i++] = car.q[3];
    b[i++] = car.v[0]; b[i++] = car.v[1]; b[i++] = car.v[2];
    b[i++] = car.w[0]; b[i++] = car.w[1]; b[i++] = car.w[2];
    b[i++] = car.steer; b[i++] = car.upsideDown; b[i++] = car.tcCut; b[i++] = car.assist.yawRate;
    const pt = car.pt;
    b[i++] = pt.gear; b[i++] = pt.rpm; b[i++] = pt.shifting; b[i++] = pt.brakeReverse === undefined ? 0 : pt.brakeReverse ? 2 : 1;
    for (let k = 0; k < 4; k += 1) {
      const w = car.wheels[k];
      b[i++] = w.compression; b[i++] = w.spin; b[i++] = w.turned; b[i++] = w.load; b[i++] = w.contact ? 1 : 0; b[i++] = w.slide; b[i++] = w.spinSlip; b[i++] = w.sideSlip; b[i++] = w.strikeCooldown ?? 0;
    }
  };
  const writeInput = (b, n) => {
    let i = sizes.atInput;
    b[i++] = n.throttle; b[i++] = n.brake; b[i++] = n.steer; b[i++] = n.handbrake; b[i++] = n.manual ? 1 : 0; b[i++] = n.shift ?? 0; b[i++] = n.fullSteering ? 1 : 0;
    b[i++] = n.boost ?? 0; b[i++] = n.traction ?? 0; b[i++] = n.stability ?? 0; b[i++] = n.hold ? 1 : 0; b[i++] = n.arcade ?? 0;
  };
  const readCar = (b, car) => {
    let i = sizes.atCar;
    const p = car.p, v = car.v;
    p[0] = b[i++]; p[1] = b[i++]; p[2] = b[i++];
    // (q and w are new arrays each step, p and v stay the same arrays, as in the JavaScript.)
    car.q = [b[i++], b[i++], b[i++], b[i++]];
    v[0] = b[i++]; v[1] = b[i++]; v[2] = b[i++];
    car.w = [b[i++], b[i++], b[i++]];
    car.steer = b[i++]; car.upsideDown = b[i++]; car.tcCut = b[i++]; car.assist.yawRate = b[i++];
    const pt = car.pt;
    pt.gear = b[i++]; pt.rpm = b[i++]; pt.shifting = b[i++];
    const reverse = b[i++];
    if (reverse !== 0) pt.brakeReverse = reverse === 2;
    for (let k = 0; k < 4; k += 1) {
      const w = car.wheels[k];
      w.compression = b[i++]; w.spin = b[i++]; w.turned = b[i++]; w.load = b[i++]; w.contact = b[i++] !== 0; w.slide = b[i++]; w.spinSlip = b[i++]; w.sideSlip = b[i++]; w.strikeCooldown = b[i++];
    }
    const n = b[sizes.atCount];
    let at = sizes.atContacts;
    for (let c = 0; c < n; c += 1, at += 10) {
      car.groundContacts.push({ corner: b[at], at: [b[at + 1], b[at + 2], b[at + 3]], normal: [b[at + 4], b[at + 5], b[at + 6]], speed: b[at + 7], slide: b[at + 8], work: b[at + 9] });
    }
  };
  function stepVehicle(car, input, dt, ground) {
    if (!canTake(car, input, ground)) return js.stepVehicle(car, input, dt, ground);
    (car.groundContacts ??= []).length = 0;
    const b = view();
    writeSpec(b, car.spec);
    writeCar(b, car);
    writeInput(b, input);
    b[sizes.atDt] = dt;
    x.kp_vehicle_step();
    readCar(view(), car);
  }
  /** For the trial: holds a car in the part, so the repeat entry drives it with nothing crossing. */
  stepVehicle.hold = (car, dt, frames) => {
    const b = view();
    writeSpec(b, car.spec);
    writeCar(b, car);
    b[sizes.atDt] = dt;
    x.kp_vehicle_prepare(frames);
  };
  return { stepVehicle };
};
