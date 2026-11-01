// node --import this: any socket, DNS lookup or fetch throws, so a build that passes under it used no network.
import dgram from "node:dgram";
import dns from "node:dns";
import net from "node:net";
import { syncBuiltinESMExports } from "node:module";

const blocked = () => { throw new Error("network blocked"); };
globalThis.fetch = blocked;
globalThis.WebSocket = blocked;
net.connect = net.createConnection = blocked;
net.Socket.prototype.connect = blocked;
dns.lookup = dns.resolve = dns.promises.lookup = dns.promises.resolve = blocked;
dgram.createSocket = blocked;
syncBuiltinESMExports();
