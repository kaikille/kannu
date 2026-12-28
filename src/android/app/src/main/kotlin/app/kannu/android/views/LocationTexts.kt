package app.kannu.android.views

import android.content.Context
import android.content.res.Resources
import android.text.format.DateFormat
import android.text.format.DateUtils
import app.kannu.android.R
import app.kannu.core.location.LocationShares.Stopped
import app.kannu.core.location.MapPerson
import app.kannu.core.models.ChatTitle
import app.kannu.core.viewmodels.LocationSharesModel
import app.kannu.core.viewmodels.ShareTrouble
import java.time.Instant
import java.time.LocalTime
import java.time.ZoneId
import java.time.temporal.ChronoUnit
import java.util.Date
import java.util.Locale
import kotlin.math.roundToLong

// What the notifications say too, which no view draws.

fun ChatTitle.text(resources: Resources): String = when (this) {
    is ChatTitle.Named -> name
    is ChatTitle.UnnamedGroup -> memberCount?.let { resources.getString(R.string.title_group_of, it) }
        ?: resources.getString(R.string.title_unnamed)
    ChatTitle.Unavailable -> resources.getString(R.string.title_unavailable)
}

/** When a share ends, in seconds since 1970, or null for one that runs until the person stops it. */
fun Context.shareEnd(until: Long?, now: Instant = Instant.now(), zone: ZoneId = ZoneId.systemDefault()): String {
    if (until == null) return getString(R.string.until_stopped)
    val end = Instant.ofEpochSecond(until)
    val today = now.atZone(zone).toLocalDate()
    val time = DateFormat.getTimeFormat(this).format(Date.from(end))
    val day = end.atZone(zone).toLocalDate()
    return when {
        end == endOfDay(now, zone) -> getString(R.string.until_midnight)
        day == today -> getString(R.string.until_time, time)
        day == today.plusDays(1) -> getString(R.string.until_time_tomorrow, time)
        else -> getString(R.string.until_time, DateUtils.formatDateTime(
            this, end.toEpochMilli(), DateUtils.FORMAT_SHOW_DATE or DateUtils.FORMAT_SHOW_TIME))
    }
}

/** The next midnight on the phone's own clock. */
fun endOfDay(now: Instant = Instant.now(), zone: ZoneId = ZoneId.systemDefault()): Instant =
    now.atZone(zone).toLocalDate().plusDays(1).atStartOfDay(zone).toInstant()

fun Resources.distance(metres: Double): String {
    val locale: Locale = configuration.locales[0]
    return when {
        metres < 1000 -> getString(R.string.metres, "%d".format(locale, metres.roundToLong().coerceAtLeast(1)))
        metres < 10_000 -> getString(R.string.kilometres, "%.1f".format(locale, metres / 1000))
        else -> getString(R.string.kilometres, "%,d".format(locale, (metres / 1000).roundToLong()))
    }
}

/** A round length of the map's scale. */
fun Resources.scale(metres: Long): String {
    val locale: Locale = configuration.locales[0]
    return if (metres < 1000) getString(R.string.metres, "%d".format(locale, metres))
    else getString(R.string.kilometres, "%,d".format(locale, metres / 1000))
}

private fun Resources.age(seconds: Long): String = when {
    seconds < 60 -> getString(R.string.age_now)
    seconds < 3600 -> getString(R.string.age_minutes, seconds / 60)
    else -> getString(R.string.age_hours, seconds / 3600)
}

/** The line under a member's name: how old the position is, until when they share and how far away it is. */
fun Context.line(person: MapPerson, distance: Double?): String {
    if (!person.isSharing) return getString(R.string.person_not_sharing)
    val position = when {
        person.position != null -> resources.age(person.age)
        person.isSilent -> getString(R.string.person_silent)
        else -> getString(R.string.person_no_position)
    }
    return listOfNotNull(
        position, person.until?.let { shareEnd(it) },
        distance?.let { getString(R.string.away, resources.distance(it)) }).joinToString(", ")
}

fun Context.text(trouble: ShareTrouble): String = when (trouble) {
    ShareTrouble.NoAnswer -> getString(R.string.share_no_answer)
    is ShareTrouble.NotTaken -> {
        val since = Instant.ofEpochSecond(trouble.since)
        val isToday = ChronoUnit.DAYS.between(
            since.atZone(ZoneId.systemDefault()).with(LocalTime.MIN), Instant.now().atZone(ZoneId.systemDefault())) == 0L
        val time = DateUtils.formatDateTime(
            this, since.toEpochMilli(),
            DateUtils.FORMAT_SHOW_TIME or if (isToday) 0 else DateUtils.FORMAT_SHOW_DATE)
        getString(if (trouble.isClockWrong) R.string.share_clock else R.string.share_not_taken, time)
    }
}

/** Null for a stop that everyone heard of. */
fun Resources.text(end: LocationSharesModel.End, title: String): String? = when (end.stopped) {
    Stopped.Told -> null
    Stopped.Waiting ->
        getString(if (end.isElsewhere) R.string.share_ended_elsewhere else R.string.share_ended_waiting, title)
    Stopped.NotKept -> getString(
        if (end.isElsewhere) R.string.share_ended_elsewhere_not_kept else R.string.share_ended_not_kept, title)
}
