/** Fraction of a ground contact segment trimmed at one endpoint.
 * Distances in metres. Both ends of a level sole stay in place. On a
 * pivot, trim the high end toward the planted end over a smooth range. */
export function soleInset(height:number, opposite:number, floor:number):number {
  const gap=Math.max(0,height-floor)-Math.max(0,opposite-floor);
  const t=Math.min(1,Math.max(0,(gap-.008)/.115));
  return .96*t*t*(3-2*t);
}

/** Write a projected heel-to-toe segment (XZ, XZ) into a packed buffer.
 * Ground strength remains a separate renderer decision. */
export function writeSoleFootprint(out:Float32Array,offset:number,heel:readonly number[],toe:readonly number[],floor:number){
  const h=soleInset(heel[1]!,toe[1]!,floor),t=soleInset(toe[1]!,heel[1]!,floor);
  const x=toe[0]!-heel[0]!,z=toe[2]!-heel[2]!;
  out[offset]=heel[0]!+h*x;
  out[offset+1]=heel[2]!+h*z;
  out[offset+2]=toe[0]!-t*x;
  out[offset+3]=toe[2]!-t*z;
}
