// frames of the icons: fighter + 30 x costume. Highlights: who, whom, the match's time, frames
const HUD2 = [62, 9], HUD4 = [3, 10, 5, 4], HUD14 = [92, 42];
// ..., film; a combo: hits and damage as well. The five KOs, and the two biggest combos that took no stock, in the match's order
const REEL2 = [[1, 2, "0:17", 211, "reel2"], [2, 1, "0:32", 211, "reel2"], [1, 2, "1:18", 211, "reel2"], [2, 1, "1:51", 405, "combo2", 5, 49], [1, 2, "2:31", 211, "reel2"], [2, 1, "2:46", 447, "combo2", 6, 56], [1, 2, "3:50", 240, "reel2"]];
const REEL4 = [[2, 4, "0:34", 344, "combo4", 4, 16], [1, 4, "0:42", 211, "reel4"], [3, 1, "0:49", 211, "reel4"], [3, 4, "1:26", 211, "reel4"], [1, 2, "1:43", 211, "reel4"], [3, 1, "2:01", 240, "reel4"]];
// the four-player match's own lists, read off the game's screen (the CPUs' third page as far as the film shows it)
const KOTIME = {1: "2:01", 2: "1:43", 3: "-:--", 4: "1:26"};
const NAMES4 = "KOs,Falls,SDs,DamageGiven,DamageTaken,DamageRecovered,PeakDamage,FlightDistance,GroundTime,AirTime,HitPercentage,GroundAttacks,AirAttacks,SmashAttacks,Attempted Grabs,Throws,Cliffhangers,ItemsThrown,ItemsGrabbed,TopSpeed,FastestPitch,LongestDrought,Transformation Time".split(",");
const totals = (...v) => NAMES4.map((n, i) => [n, "" + v[i]]);
const byPlayer = (others, k, f) => [["KOs", ""], ...others.map((o, i) => ["P " + o, "" + k[i]]), ["Falls", ""], ...others.map((o, i) => ["P " + o, "" + f[i]]), ["SDs", "0"]];
const bonus = s => s.split(",").map(x => { const i = x.lastIndexOf(" "); return [x.slice(0, i), x.slice(i + 1)]; });
const LISTS4 = {
  1: [byPlayer([2, 3, 4], [2, 1, 1], [0, 2, 0]), totals(4, 2, 0, 404, 297, 0, 156, 542, 53, 68, 67, 34, 42, 1, 18, 10, 5, 1, 0, 271, 186, 14, 0),
      bonus("Combo King 2500,Backstabber 2000,Meteor Smash 800,All Aerial 4000,150% Damage 1000,Compass Tosser 3500,Statue 500,Ambler 2500,Marathon Man 2000,Eagle 1500,Elbow Room 2000,Skid Master 1000,Cliffhanger 2000,Life on the Edge 2400,Punching Bag 100,Crowd Favorite 2500,Lost in Space 2000,Lost Luggage 3000,Predator -1500,Stalker -1000,Star KO 1200,Cheap KO 500,Timely KO 14000,Special KO 3200,Avenger KO 2500,Item-less 1800,KO Master 1500,Offensive Master 1000,KOs 2000,Falls -1000")],
  2: [byPlayer([1, 3, 4], [0, 0, 0], [2, 0, 0]), totals(0, 2, 0, 293, 303, 0, 207, 593, 53, 51, 44, 59, 25, 2, 7, 2, 0, 11, 0, 186, 118, 10, 0), bonus("Combo King 2500,Backstabber 2000,Smash King 3000,200% Damage 3000,Pummeler 1500,Statue 500,Ambler 2500")],
  3: [byPlayer([1, 2, 4], [2, 0, 1], [1, 0, 0]), totals(3, 1, 0, 306, 321, 0, 199, 488, 73, 47, 42, 67, 29, 4, 8, 3, 0, 0, 0, 132, 271, 10, 0), bonus("Combo King 2500,Backstabber 2000,Smash King 3000,First Strike 500,150% Damage 1000,Pummeler 1500,Statue 500")],
  4: [byPlayer([1, 2, 3], [0, 0, 0], [1, 0, 1]), totals(0, 2, 0, 186, 273, 0, 139, 591, 35, 51, 46, 28, 22, 2, 1, 0, 2, 3, 0, 143, 117, 13, 0), bonus("Combo King 2500,Backstabber 2000,Meteor Survivor 2000,Smash King 3000,Statue 500,Ambler 2500,Marathon Man 2000")],
};
