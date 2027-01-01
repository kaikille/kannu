// The name an account goes by until it gives one of its own: two words picked by its id, the same as in
// Kannu's apps, whose library makes them. Two accounts can have the same one.
//
// The words and the rule are MDK's, from crates/marmot-app/src/profile_pseudonyms.rs at the version
// the apps use, https://github.com/marmot-protocol/mdk, under the MIT License:
//
//   Copyright (c) 2024-2026 Internet Privacy Foundation
//
//   Permission is hereby granted, free of charge, to any person obtaining a copy of this software and
//   associated documentation files (the "Software"), to deal in the Software without restriction,
//   including without limitation the rights to use, copy, modify, merge, publish, distribute,
//   sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is
//   furnished to do so, subject to the following conditions:
//
//   The above copyright notice and this permission notice shall be included in all copies or
//   substantial portions of the Software.
//
//   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT
//   NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
//   NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
//   DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT
//   OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
import { sha256 } from './build/marmot.js';

const FIRST = `
  Agile Amber Angry Balanced Bold Brave Breezy Bright Brisk Bubbly Calm Caring Cheerful Clear
  Clever Coral Cosmic Cozy Crimson Crisp Curious Daring Dawn Deep Diamond Dreamy Eager Earnest
  Easy Electric Emerald Festive Fiery Fleet Forest Fresh Frosty Gentle Glad Golden Graceful Grand
  Grateful Green Happy Hardy Hearty Hidden Honest Hopeful Humble Indigo Ivory Jade Jolly Kind
  Lively Loyal Lucky Majestic Maple Mellow Merry Mighty Mindful Misty Modest Mossy Neat Nifty
  Nimble Noble Olive Open Patient Peaceful Plum Polar Proud Quiet Radiant Rapid Ready Restful
  Rosy Ruby Rustic Sage Scarlet Serene Sharp Shiny Silver Sincere Sky Smooth Solar Solid Spirited
  Spry Steady Stellar Stormy Sturdy Sunlit Sunny Swift Tame Tangy Tender Tidy Topaz Tranquil
  Trusty Twilight Upbeat Valiant Verdant Vivid Warm Willing Winsome Wise Witty Wondrous Woodland
  Young Zesty
`.trim().split(/\s+/);

const SECOND = `
  Albatross Alpaca Ant Antelope Armadillo Badger Bat Bear Beaver Bee Bison Bluebird Bobcat
  Bullfrog Bumblebee Butterfly Camel Caribou Cat Caterpillar Cheetah Chickadee Chinchilla
  Chipmunk Cobra Condor Cougar Crab Crane Cricket Crow Deer Dingo Dolphin Dove Dragonfly Duck
  Eagle Egret Elephant Elk Falcon Fawn Ferret Finch Firefly Flamingo Flounder Fox Gazelle Gecko
  Giraffe Goat Goose Gopher Grouse Hare Hawk Hedgehog Heron Hippo Hornet Horse Hummingbird Ibex
  Iguana Jackal Jaguar Jay Kestrel Kingfisher Kiwi Koala Ladybug Lark Leopard Lion Llama Lynx
  Macaw Magpie Mallard Manatee Marmot Meerkat Mink Mole Mongoose Monkey Moose Mouse Narwhal Newt
  Nightingale Octopus Opossum Orca Oriole Ostrich Otter Owl Panda Parrot Peacock Pelican Penguin
  Pheasant Pigeon Pony Porcupine Puffin Quail Rabbit Raccoon Ram Raven Reindeer Rhino Roadrunner
  Robin Salamander Salmon Seal Swan Tiger Turtle Wolf Yak
`.trim().split(/\s+/);

// `account` is the id as 64 hex digits in lower case, whose text is what counts.
export function pseudonym(account) {
  const digest = sha256(new TextEncoder().encode(account));
  const pick = (words, at) => words[(digest[at] * 256 + digest[at + 1]) % words.length];
  return `${pick(FIRST, 0)} ${pick(SECOND, 2)}`;
}
