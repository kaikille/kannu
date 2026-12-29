import Foundation
import Testing
@testable import KannuCore

@Suite struct MapPeopleTests {
    private typealias Sharer = LocationShares.Sharer
    private let now = 1_766_500_000
    private let members = ["alice", "bob", "carol"].map { GroupMember(id: $0, displayName: $0.capitalized) }

    private func people(_ sharers: [Sharer], own: String = "alice") -> [MapPerson] {
        MapPerson.people(members, sharers: sharers, ownID: own, now: now)
    }

    @Test func thoseWhoShareComeFirstAndThePersonsOwnBeforeThem() {
        let sharers = ["bob", "carol"].map { Sharer(accountID: $0, until: nil, announcedAt: now) }
        #expect(people(sharers, own: "carol").map(\.id) == ["carol", "bob", "alice"])
        #expect(people([], own: "carol").map(\.id) == ["alice", "bob", "carol"])
    }

    @Test func aSharerHasTheirPositionAndItsAge() {
        let position = Position(latitude: 1.5, longitude: 2.5, accuracy: 30, measuredAt: now - 90)
        let people = people([
            Sharer(accountID: "bob", until: now + 60, announcedAt: now - 100, position: position, age: 90)
        ])
        #expect(
            people.first
                == MapPerson(
                    accountID: "bob", name: "Bob", isSharing: true, until: now + 60, position: position, age: 90))
        #expect(people.last == MapPerson(accountID: "carol", name: "Carol"))
        #expect(people[1].isOwn)
    }

    @Test func onlyAShareADayOldIsSilentWithoutAPosition() {
        func isSilent(_ announcedAt: Int, _ position: Position? = nil) -> Bool? {
            people([Sharer(accountID: "bob", until: nil, announcedAt: announcedAt, position: position)]).first?.isSilent
        }
        #expect(isSilent(now - day + 1) == false)
        #expect(isSilent(now - day) == true)
        let position = Position(latitude: 1.5, longitude: 2.5, accuracy: 30, measuredAt: now)
        #expect(isSilent(now - 2 * day, position) == false)
    }

    @Test func nobodyOutsideTheGroupIsListed() {
        let alone = MapPerson.people(
            [members[0]], sharers: [Sharer(accountID: "bob", until: nil, announcedAt: now)], ownID: "alice", now: now)
        #expect(alone.map(\.id) == ["alice"])
    }
}

@Suite struct MapFrameTests {
    private func at(_ latitude: Double, _ longitude: Double) -> Position {
        Position(latitude: latitude, longitude: longitude, accuracy: 5, measuredAt: 0)
    }

    /// Metres of the frame, up and across its middle.
    private func size(_ frame: MapFrame) -> (height: Double, width: Double) {
        let (middle, east) = ((frame.south + frame.north) / 2, (frame.west + frame.east) / 2)
        return (
            at(frame.south, east).distance(to: at(frame.north, east)),
            at(middle, frame.west).distance(to: at(middle, frame.east))
        )
    }

    @Test func aDegreeOfLatitudeIs111Kilometres() {
        #expect(abs(at(60, 25).distance(to: at(61, 25)) - 111_195) < 1)
        #expect(abs(at(60, 25).distance(to: at(60, 26)) - 55_597) < 5)
        #expect(at(60, 25).distance(to: at(60, 25)) == 0)
        #expect(abs(at(0, 179.5).distance(to: at(0, -179.5)) - 111_195) < 1)
    }

    @Test func aFrameHoldsEveryoneAndIsNeverCloserThanAFewStreets() throws {
        #expect(MapFrame([]) == nil)
        let wide = try #require(MapFrame([at(60, 24), at(61, 26), at(60.5, 25)]))
        #expect(abs(wide.south - 60) < 1e-9 && abs(wide.north - 61) < 1e-9)
        #expect(abs(wide.west - 24) < 1e-9 && abs(wide.east - 26) < 1e-9)

        for latitude in [0.0, 60.17, -45] {
            let one = try #require(MapFrame([at(latitude, 24.9)]))
            #expect(abs(size(one).height - 400) < 1)
            #expect(abs(size(one).width - 400) < 1)
        }
        let pole = try #require(MapFrame([at(90, 0)]))
        #expect(pole.north == 90 && pole.east - pole.west <= 360)
    }

    @Test func aFrameAroundOnePositionHoldsItsCircle() throws {
        var rough = at(60.17, 24.9)
        #expect(MapFrame(around: rough) == MapFrame([rough]))
        rough.accuracy = 2000
        let frame = try #require(MapFrame(around: rough))
        #expect(abs(size(frame).height - 6000) < 1 && abs(size(frame).width - 6000) < 1)
    }

    @Test func aScaleBarIsTheLongestRoundOneThatFits() {
        #expect(MapScale(metresPerPoint: 1, maxWidth: 99) == MapScale(metresPerPoint: 1, maxWidth: 50))
        #expect(MapScale(metresPerPoint: 1, maxWidth: 99)?.metres == 50)
        #expect(MapScale(metresPerPoint: 1, maxWidth: 100)?.metres == 100)
        #expect(MapScale(metresPerPoint: 30, maxWidth: 100)?.metres == 2000)
        #expect(MapScale(metresPerPoint: 4, maxWidth: 100)?.width == 50)
        #expect(MapScale(metresPerPoint: 0.001, maxWidth: 100) == nil)
        #expect(MapScale(metresPerPoint: 0, maxWidth: 100) == nil)
    }
}
