/*
 * Swiftify, a spotify player for desktop
 * Copyright (C) 2026  shred0s
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

use std::collections::HashSet;

use librespot::{
    core::{Session, SpotifyId, SpotifyUri},
    protocol::{
        autoplay_context_request::AutoplayContextRequest, context::Context,
        context_track::ContextTrack,
    },
};

use crate::playlist::tracks_json;

const SUGGESTION_COUNT: usize = 50;

pub async fn suggested_tracks_json(
    session: &Session,
    sources: &str,
    seen: &str,
) -> Result<String, String> {
    let seen: Vec<String> = seen.lines().map(str::to_owned).collect();
    let mut failure = None;
    for source in sources.lines() {
        let request = AutoplayContextRequest {
            context_uri: Some(source.to_owned()),
            recent_track_uri: seen.clone(),
            ..Default::default()
        };
        match session.spclient().get_autoplay_context(&request).await {
            Ok(context) => {
                let uris = context_uris(&context, &seen);
                if !uris.is_empty() {
                    return tracks_json(session, &uris).await;
                }
            }
            Err(error) => failure = Some(error),
        }
    }
    match failure {
        Some(error) => Err(format!("Spotify would not suggest any songs: {error}")),
        None => tracks_json(session, &[]).await,
    }
}

fn context_uris(context: &Context, seen: &[String]) -> Vec<String> {
    let mut known: HashSet<String> = seen.iter().cloned().collect();
    context
        .pages
        .iter()
        .flat_map(|page| &page.tracks)
        .filter_map(track_uri)
        .filter(|uri| known.insert(uri.clone()))
        .take(SUGGESTION_COUNT)
        .collect()
}

fn track_uri(track: &ContextTrack) -> Option<String> {
    if !track.uri().is_empty() {
        return track
            .uri()
            .starts_with("spotify:track:")
            .then(|| track.uri().to_owned());
    }
    let id = SpotifyId::from_raw(track.gid()).ok()?;
    SpotifyUri::Track { id }.to_uri().ok()
}

#[cfg(test)]
mod tests {
    use librespot::protocol::{
        context::Context, context_page::ContextPage, context_track::ContextTrack,
    };

    use super::{SUGGESTION_COUNT, context_uris};

    fn named(uri: &str) -> ContextTrack {
        ContextTrack {
            uri: Some(uri.to_owned()),
            ..Default::default()
        }
    }

    fn context(pages: Vec<Vec<ContextTrack>>) -> Context {
        Context {
            pages: pages
                .into_iter()
                .map(|tracks| ContextPage {
                    tracks,
                    ..Default::default()
                })
                .collect(),
            ..Default::default()
        }
    }

    #[test]
    fn each_song_comes_once_and_never_again() {
        let context = context(vec![
            vec![named("spotify:track:a"), named("spotify:track:b")],
            vec![named("spotify:track:a"), named("spotify:track:c")],
        ]);
        assert_eq!(
            context_uris(&context, &["spotify:track:b".to_owned()]),
            ["spotify:track:a", "spotify:track:c"]
        );
    }

    #[test]
    fn only_songs_are_kept_and_a_raw_id_is_named() {
        let raw = ContextTrack {
            gid: Some(vec![1; 16]),
            ..Default::default()
        };
        let uris = context_uris(
            &context(vec![vec![
                named("spotify:episode:x"),
                raw,
                ContextTrack::default(),
            ]]),
            &[],
        );
        assert_eq!(uris.len(), 1);
        assert!(uris[0].starts_with("spotify:track:"));
    }

    #[test]
    fn a_long_answer_is_cut_short() {
        let tracks = (0..SUGGESTION_COUNT + 5)
            .map(|index| named(&format!("spotify:track:{index}")))
            .collect();
        assert_eq!(context_uris(&context(vec![tracks]), &[]).len(), SUGGESTION_COUNT);
    }
}
